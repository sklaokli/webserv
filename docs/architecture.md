# System Architecture

This document summarizes how **webserv** is structured across modules, how a request flows through the single `epoll` event loop, and how the codebase complies with C++98 and the 42 Webserv subject (v24.1).

---

## High-Level Data Flow

```mermaid
flowchart LR
    CONF["Config File (.conf)"] --> CFG["Config & ConfigParser (#2)"]
    CFG --> SRV["Server & Epoll Poller (#6)"]
    CLI["Client (Browser / curl / Tester)"] <-->|"Non-blocking TCP"| SRV
    SRV --> PARSER["HTTP/1.1 Request Parser (#5)"]
    PARSER --> FMH["FileMethodHandler (#9)"]
    FMH --> RTR["Router / Static / AutoIndex (#8)"]
    RTR -->|"RESPONSE (200/301/4xx/5xx)"| RESP["HttpResponse::serialize()"]
    RTR -->|"METHOD_HANDLER (POST/PUT/DELETE)"| FMH
    FMH -->|"200 / 201 / 204 / 4xx"| RESP
    RTR -->|"CGI_HANDLER (.py/.sh/.bla)"| CGI["CgiSession & CgiHandler (#7)"]
    CGI <-->|"Non-blocking Pipes via Server epoll"| SRV
    CGI -->|"200 / 201 / 502 / 504"| RESP
    RESP --> SRV
```

---

## Startup & Shutdown Lifecycle

Entry point: [src/main.cpp](../src/main.cpp)

1. **CLI Parsing (`parseArgs`):** Supports `-d`/`--debug`, `-t`/`--test`, and an optional config path (defaults to `conf/default.conf`). Rejects unknown flags, duplicate options, or extra arguments with exit code `1`.
2. **Fail-Fast Configuration Load (`Config::load`):** Tokenizes, parses, validates, and resolves all inheritance and default-server rules before opening any socket. Exits `0` immediately when `-t`/`--test` is set.
3. **Server Initialization (`Server::Server`):**
   - Installs `std::signal()` handlers (`SIGINT`, `SIGTERM`, and ignores `SIGPIPE`).
   - Groups `ServerConfig` blocks by `host:port`, opens one non-blocking `ListenSocket` per unique endpoint, registers them in the singleton `Poller`, and logs clickable `http://<host>:<port>` URLs in config order.
4. **Event Loop (`Server::run` / `Server::pollOnce`):**
   - Runs a single `epoll_wait` loop (`EPOLL_TIMEOUT_MS = 1000`, `MAX_EVENTS = 1024`) multiplexing listening sockets, client connections, and CGI stdin/stdout pipes.
   - Defers handler destruction via `_pendingClose` / `_pendingDelete` so handlers can never invalidate iterators or cause use-after-free while dispatching.
   - Runs periodic idle/CGI timeout checks (`checkTimeouts()`) and child reaping (`reapZombies()`).
5. **Graceful Shutdown (`Server::shutdown`):**
   - Triggered on `SIGINT`/`SIGTERM` (printing a newline after terminal `^C` on `SIGINT`).
   - Removes all fds from `Poller`, deletes all handlers (closing sockets/pipes and terminating active CGI children), closes the `epoll` fd, and reaps remaining children.

---

## Module Boundaries & Ownership

| Layer | Owns | Does Not Own |
| :--- | :--- | :--- |
| **Config (`#2`)** | Lexing, syntax/semantic validation, directive inheritance, `Utils`, `Logger` | Binding sockets, checking files on disk, `Host` header dispatch |
| **Server (`#6`)** | Single `Poller` (`epoll`), `ListenSocket`, `Connection` buffers/timeouts, `IEventHandler` lifecycle | HTTP parsing, URL routing, filesystem writes, CGI protocol |
| **HTTP Parser (`#5`)** | Incremental HTTP/1.1 framing, header parsing, chunked decoding, `Host` virtual-host selection *(in progress)* | Socket multiplexing, static file serving, upload storage |
| **Router (`#8`)** | URL normalization, prefix matching, `upload_store`/`alias`/`root`, `405`/`Allow`, redirects, static files, `AutoIndex`, `HttpResponse` | Socket I/O, request framing, file mutation, CGI execution |
| **Uploads (`#9`)** | `client_max_body_size` enforcement, `POST` (multipart & raw), `PUT`, `DELETE`, atomic rollback | Chunked transfer decoding, socket I/O |
| **CGI (`#7`)** | Script validation, RFC 3875 env, non-blocking pipes, `fork`/`dup2`/`chdir`/`execve`, `CgiSession` epoll integration, 5s timeout, CGI response parsing | URL routing, `PATH_INFO` extraction (`#8`), client socket writes |

---

## C++98 & 42 Subject Compliance (v24.1)

| Requirement | How Webserv Enforces It |
| :--- | :--- |
| **C++98 strict** | Compiled with `-Wall -Wextra -Werror -std=c++98 -pedantic`; uses `std::size_t` (`<cstddef>`), no C++11 features, no external libraries. |
| **Single `poll`/`epoll` loop** | Singleton `Poller` calls `epoll_create(1)` once and monitors every listening socket, client socket, and CGI pipe. Regular disk files are exempt per subject. |
| **No `errno` after socket/pipe I/O** | `Connection::handleRead/Write()`, `CgiHandler::stepRead/Write()`, `PathResolver::readRegular()`, and `FileMethodHandler::writeAll()` act strictly on return values (`<= 0`) without inspecting `errno`. |
| **Allowed external functions** | Uses `epoll_create(1)` (not `epoll_create1`), `std::signal()` (not `sigaction`), `getaddrinfo()`/`ntohl()` (not `inet_ntoa`/`inet_pton`), `std::remove()` (not `unlink`), and `/proc/self/fd/<fd>` + `O_NOFOLLOW` (not `realpath`/`lstat`/`openat`/`fstat`). Verified via `nm -u webserv`. |
| **Allowed `fcntl()` flags** | Uses `F_SETFL` with `O_NONBLOCK` and `F_SETFD` with `FD_CLOEXEC` (Linux requires `F_SETFD` for `FD_CLOEXEC`; `F_GETFL`/`F_GETFD` are never used). |
| **No leaks / no zombies** | RAII wrappers (`FileHandle`, `DirectoryHandle`, `UploadTransaction`, `Connection`, `CgiHandler`, `CgiSession`), `FD_CLOEXEC` on all fds, and deterministic `SIGKILL` + `waitpid` cleanup. |

---

## Integration Notes & Known Backlog

- **Pending (`#5`):** `Connection::processRequest()` ([src/server/Connection.cpp:144-156](../src/server/Connection.cpp#L144-L156)) currently responds with a stub `200 OK` placeholder until the HTTP/1.1 request parser wires `Router::route()`, `FileMethodHandler::handle()`, and `CgiSession`.
- **Tracked in Issue `#53` (post-`#5` hardening):**
  1. Per-fd `try/catch` in `Server::pollOnce()` and `Server::checkTimeouts()` so handler exceptions/OOM cannot terminate the server.
  2. Cap CGI stdout buffer (`MAX_OUTPUT_SIZE`) in `CgiHandler::stepRead()`.
  3. Eliminate PID-reaping race between `Server::reapZombies()` and `CgiHandler::_pid`.
  4. Require `S_ISREG` in `Utils::readFile()` to reject FIFOs/device files as config paths.
