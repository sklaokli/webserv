# Module #7 — CGI Subprocess Engine (RFC 3875) & `CgiSession`

- **Issue:** `#7` (sub-issues `#26`–`#30`, merged via PR `#36` & `#49`, debug logs in PR `#52`)
- **Owner:** `sklaokli`
- **Depends On:** Module `#6` ([server.md](./server.md)), Module `#8` ([router.md](./router.md))
- **Test Suite:** [tests/cgi/test_cgi.cpp](../../tests/cgi/test_cgi.cpp) (`48` checks, Valgrind clean)

---

## 1. Scope & Boundaries

Executes external CGI scripts (`.py`, `.sh`, `.php`, `.bla`, etc.) **100% non-blocking** inside `Server`'s single `epoll` event loop without pipe deadlocks on multi-megabyte bodies, fd leaks, or zombie processes.

| Owned by `#7` | Owned by Other Modules |
| :--- | :--- |
| Pre-`fork` script security validation (`validateScript` via `PathResolver::openBeneath`) | Matching `cgi_ext` and extracting `PATH_INFO` (`#8`) |
| Bidirectional pipes, `O_NONBLOCK` + `FD_CLOEXEC`, `fork`, `dup2`, `chdir`, `execve` | De-chunking request bodies & enforcing `client_max_body_size` (`#5`, `#9`) |
| RFC 3875 env (`REQUEST_METHOD`, `QUERY_STRING`, `SCRIPT_FILENAME`, `PATH_INFO`, `CONTENT_LENGTH`, `HTTP_*`) | Writing serialized HTTP responses to client sockets (`#5`, `#6`) |
| Registering stdin/stdout pipes into `Server`/`Poller` via `CgiSession` + `PipeHandler` | Building `CgiHandler::Request` inside `Connection` (`#5`) |
| 5-second timeout (`504`), client-disconnect `cancel()`, CGI header parsing -> `HttpResponse` (`502` on malformed output) | Cookies / session storage (`#10`) |

---

## 2. Files & Architecture

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| [CgiHandler.hpp](../../include/cgi/CgiHandler.hpp) | [CgiHandler.cpp](../../src/cgi/CgiHandler.cpp) | Subprocess lifecycle (`start`, `stepWrite`, `closeStdin`, `stepRead`, `finishRead`, `reap`, `terminate`), RFC 3875 env, `validateScript()`, `buildResponse()`, `toHttpResponse()` |
| [CgiSession.hpp](../../include/cgi/CgiSession.hpp) | [CgiSession.cpp](../../src/cgi/CgiSession.cpp) | `ICgiListener` callback interface & `CgiSession` (with nested `PipeHandler : IEventHandler`) integrating CGI pipes into `Server`/`Poller` |
| [Server.hpp](../../include/server/Server.hpp) | [Server.cpp](../../src/server/Server.cpp) | Provides `detachHandler(fd)`, `pollOnce()`, `onTimeout()`, and `reapZombies()` |

```mermaid
sequenceDiagram
    participant Caller as Connection / Caller
    participant Sess as CgiSession
    participant Srv as Server / Poller (epoll)
    participant CGI as Child Process (execve)

    Caller->>Sess: validateScript() -> session.start(interpreter, req)
    Sess->>CGI: pipe() x2 + fork() + dup2() + chdir() + execve()
    Sess->>Srv: registerHandler(stdinPipe, EPOLLOUT)
    Sess->>Srv: registerHandler(stdoutPipe, EPOLLIN)

    loop Single epoll_wait loop
        Srv-->>Sess: EPOLLOUT on stdinFd -> stepWrite()
        Note over Sess,Srv: Once body sent: detachHandler(stdinFd) -> closeStdin() (EOF)
        Srv-->>Sess: EPOLLIN on stdoutFd -> stepRead()
    end

    alt Normal EOF on stdoutFd
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: finishRead() -> close fds + waitpid(WNOHANG)
        Sess->>Caller: onCgiComplete(HttpResponse 200/201/502)
    else Timeout (5s) in Server::checkTimeouts()
        Srv->>Sess: PipeHandler::onTimeout()
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: terminate() -> kill(SIGKILL) + waitpid(0)
        Sess->>Caller: onCgiComplete(HttpResponse 504)
    else Client disconnects mid-CGI
        Caller->>Sess: cancel() (suppresses callback)
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: terminate() -> kill(SIGKILL) + waitpid(0)
    end
```

---

## 3. Key Design Decisions

- **Deadlock-Free Large Bodies:** Both `stdinFd` (`EPOLLOUT`) and `stdoutFd` (`EPOLLIN`) are non-blocking and multiplexed simultaneously in `Server`'s `epoll` loop, preventing pipe buffer deadlocks on large `POST` payloads (tested at `1.5 MB`). Empty request bodies close `stdinFd` immediately so the script sees `EOF`.
- **Detach-Before-Close Ordering:** `CgiHandler` separates I/O (`stepWrite`/`stepRead`) from fd teardown (`closeStdin`/`finishRead`) so `CgiSession` always calls `_server.detachHandler(fd)` (removing from `Poller` before `close(fd)` and deferring `PipeHandler` deletion) without triggering `EBADF` or use-after-free.
- **Drain Before HUP (`EPOLLIN | EPOLLHUP`):** `PipeHandler::handleEvent()` checks `EPOLLIN` before `EPOLLERR | EPOLLHUP` so trailing bytes buffered in a pipe when the child exits are never dropped.
- **Script Validation & Response Parsing:**
  - `validateScript()` uses `PathResolver::openBeneath()` to enforce existence (`404`), no symlinks (`O_NOFOLLOW` -> `403`), and `S_ISREG` (`403`) prior to `fork()`.
  - `buildResponse()` / `toHttpResponse()` accepts `\r\n\r\n` or `\n\n`, parses `Status: <code> <reason>` (default `200 OK`), preserves multi-value headers (e.g. multiple `Set-Cookie`) via `HttpResponse::addHeader()`, and falls back to `Router::error(502, server)` or `Router::error(504, server)` (respecting custom `error_page`).
- **Callback Re-entrancy & Lifecycle Logs:** `CgiSession::finish()` sets `_completed = true`, detaches pipes, and clears `_listener` before invoking `listener->onCgiComplete(response)` as its final action (safe if the callback deletes `CgiSession`). Lifecycle transitions (`start`, `complete`, `timeout`, `cancel`) emit `Logger::debug(...)` logs when built/run in debug mode.
- **Pre-`fork()` Hygiene:** Flushes `std::cout`/`std::cerr` before `fork()`, calls `std::exit(127)` on child setup/`execve` failure, and uses `kill(_pid, SIGKILL)` + `waitpid(_pid, &status, 0)` in `terminate()`.

---

## 4. 42 Compliance & Security

- **Single `epoll` Loop & No `errno` After I/O:** Reuses `Server`'s `Poller`; `stepWrite()`/`stepRead()` act strictly on `write()`/`read()` return values (`<= 0`).
- **Allowed External Symbols:** `pipe`, `fork`, `dup2`, `chdir`, `execve`, `fcntl`, `read`, `write`, `close`, `waitpid`, `kill`.
- **Bounded Output & Deterministic Reaping:** `CgiHandler::stepRead()` caps `_rawOutput` at `MAX_OUTPUT_SIZE` (`16 MiB`, returning `502 Bad Gateway` if exceeded), and `finishRead()` deterministically reaps/terminates its own child PID (`_pid` -> `-1`) while `Server::reapZombies()` only runs on `shutdown()` so active CGI PIDs are never stolen by `waitpid(-1, ...)`.

---

## 5. Testing

```sh
make test-cgi             # 48 checks under Valgrind (GET/POST, 1.5 MB body, 16 MiB cap 502, chdir, /bin/sh, 502/504, cancel, Server/epoll)
make test-cgi DETAILS=1   # Per-check expected / actual breakdown
```

See [evaluation.md](../evaluation.md#cgi-7) for peer-evaluation Q&A.
