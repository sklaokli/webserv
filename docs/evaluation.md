# Peer-Evaluation Guide (42 Defense)

Quick reference for explaining architectural choices, subject compliance, and security guarantees during the 42 peer evaluation.

---

## Pre-Evaluation Verification Checklist

```sh
# 1. Clean build with strict C++98 flags
make -j re

# 2. Verify zero forbidden external symbols
nm -u webserv | awk '{print $2}' | grep -v '^_Z\|^__\|^_GLOBAL\|^_ITM\|^_Unwind' | sort -u

# 3. Run full test suite under Valgrind (378 checks, 0 leaks)
make -j re DEBUG=1 && make test DEBUG=1

# 4. Run 60-second idle-client timeout test
python3 tests/server/test_server.py --timeout ./webserv

# 5. Validate default and evaluation configs
./webserv -t -d conf/default.conf
./webserv -t -d conf/eval.conf
```

> **Submission reminder:** Before pushing to Vogsphere, remove `docs/` and `tests/` if only deliverables are required — the root `Makefile` uses `-include tests/tests.mk` and builds cleanly without them.

---

## Frequently Asked Evaluation Questions

### Configuration (`#2`)
- **Why reject `0.0.0.0:8080` together with `127.0.0.1:8080` at parse time?**
  On Linux, binding `0.0.0.0:8080` claims all interfaces on port 8080, so a second `bind()` on `127.0.0.1:8080` fails with `EADDRINUSE`. Catching it in `ConfigParser` fails fast with an exact `line:column`.
- **Why does `LocationConfig` track `_hasClientMaxBodySize` separately from `_clientMaxBodySize == 0`?**
  `0` means "unlimited" (matching NGINX). Without an explicit flag, a `location` setting `client_max_body_size 0;` inside a `server` with `1M` would silently inherit `1M`.
- **Why lowercase `server_name` during parsing?**
  RFC 9110 defines hostnames as case-insensitive; lowercasing once makes both duplicate checks and runtime `Host` matching consistent.

### Server & `epoll` (`#6`)
- **Why is there only one `Poller` instance?**
  The subject requires a single `poll()`/`epoll()` loop for all network and CGI pipe I/O. Making `Poller` a singleton guarantees only one `epoll_create(1)` fd exists across the process.
- **Why use `EPOLLOUT` on demand instead of always enabling it?**
  A socket is almost always writable; leaving `EPOLLOUT` permanently enabled causes a busy-spin (`100%` CPU). `Connection::getDesiredEvents()` enables `EPOLLOUT` only when `_writeOffset < _writeBuffer.size()`, synced via `Server::syncEvents()`.
- **Why defer handler deletion (`_pendingClose` / `_pendingDelete`)?**
  Deleting a `Connection` or `PipeHandler` inside its own `handleEvent()` or while iterating `Server::_handlers` would cause use-after-free. Deferring deletion until after dispatch returns keeps memory access safe.
- **Why does the codebase use `fcntl(fd, F_SETFD, FD_CLOEXEC)` alongside `F_SETFL`?**
  On Linux, `FD_CLOEXEC` is a descriptor flag controlled by `F_SETFD` (passing it to `F_SETFL` has no effect). Setting `FD_CLOEXEC` ensures forked CGI children never inherit listening sockets, client sockets, or the `epoll` fd.

### Router, Static Files & AutoIndex (`#8`)
- **Why decode percent-encoding exactly once before checking `..`?**
  Without decoding first, `/%2e%2e/etc/passwd` bypasses `..` checks; decoding twice turns `/%252e%252e/` into `/../`, which violates HTTP semantics.
- **Why traverse paths via `/proc/self/fd/<fd>/<part>` + `O_NOFOLLOW` instead of string prefix checks?**
  A symlink inside `root` has a path starting with `root` but can resolve to `/etc/passwd`, and `realpath`/`lstat`/`openat`/`fstat` are forbidden by the subject. Opening one component at a time from a pinned directory fd with `O_NOFOLLOW` blocks symlink escapes using only allowed syscalls.
- **Why pass `O_NONBLOCK` when opening static files?**
  Prevents the server from blocking indefinitely if a requested path is a FIFO (named pipe).

### File Uploads, `PUT` & `DELETE` (`#9`)
- **Why use `std::remove()` instead of `unlink()`?**
  `unlink()` is not in the subject's allowed external function table, whereas `std::remove()` is standard C++98 (`<cstdio>`). `deleteFile()` verifies `S_ISREG` before calling `std::remove()`, so directories are always rejected with `403`.
- **How are binary uploads protected from corruption and partial failures?**
  `MultipartParser` records zero-copy `(offset, length)` slices into `std::string` (safe with embedded `\0`), `writeAll()` writes raw bytes directly via `write(fd, ...)`, `O_CREAT | O_EXCL | O_NOFOLLOW` prevents overwrites/symlinks, and `UploadTransaction` removes newly created files on rollback if a later file fails (`409`/`500`).

### CGI (`#7`)
- **Why `chdir()` into the script directory before `execve()`?**
  Required by the subject so CGI scripts can open sibling files using relative paths (`argv[1]` is the script basename).
- **How are pipe deadlocks avoided on large `POST` bodies (>1 MB)?**
  Both `stdin` and `stdout` pipes are set `O_NONBLOCK` and registered simultaneously in `Server`'s `epoll` loop (`EPOLLOUT` and `EPOLLIN`), allowing interleaved writes and reads until stdin closes (`EOF`) and stdout finishes.
- **What happens when a CGI script hangs or the client disconnects early?**
  After 5 seconds, `Server::checkTimeouts()` invokes `PipeHandler::onTimeout()`, which detaches both pipes, kills the child (`SIGKILL` + `waitpid`), and delivers `504 Gateway Timeout`. If the client disconnects first, `CgiSession::cancel()` suppresses the callback, detaches pipes, and kills/reaps the child with zero fd or zombie leaks.
