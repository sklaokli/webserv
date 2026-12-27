# Module #6 — Epoll Poller, Sockets & Server Event Loop

- **Issue:** `#6` (refined in PR `#43`, `#49`, and `#52`)
- **Owner:** `pibasri` (`Kawaiiow`)
- **Depends On:** Module `#2` ([config.md](./config.md))
- **Test Suites:** [test_poller.cpp](../../tests/server/test_poller.cpp) (`17`), [test_connection.cpp](../../tests/server/test_connection.cpp) (`41`), [test_server.py](../../tests/server/test_server.py) (`11`) — `69` checks total, Valgrind clean

---

## 1. Scope & Boundaries

Implements the single non-blocking `epoll` event loop, TCP listening sockets, client connection lifecycle, signal-driven shutdown, idle/CGI timeout sweeping, and generic `IEventHandler` dispatch shared by both network sockets and CGI pipes (`#7`).

| Owned by `#6` | Owned by Other Modules |
| :--- | :--- |
| Singleton `Poller` wrapping `epoll_create(1)` / `epoll_ctl` / `epoll_wait` | Parsing config files (`#2`) |
| `ListenSocket` creation (`getaddrinfo`, `SO_REUSEADDR`, `O_NONBLOCK`, `FD_CLOEXEC`, `bind`, `listen`, `accept`) | HTTP/1.1 request framing, `Host` lookup & `IRequestHandler` implementation (`#5`) |
| `Connection` non-blocking `recv`/`send`, dynamic `EPOLLOUT`, and 60s inactivity timeout | URL routing, static files, uploads & `DELETE` (`#8`, `#9`) |
| `Server` event loop (`pollOnce`, `registerHandler`, `detachHandler`, `syncEvents`, `checkTimeouts`, `reapZombies`, `shutdown`) | CGI pipe I/O and process control (`#7`) |
| `SIGINT`/`SIGTERM` graceful shutdown, `SIGPIPE` ignore, startup endpoint logging | Cookies & sessions (`#10`) |

---

## 2. Files & Architecture

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| [IEventHandler.hpp](../../include/server/IEventHandler.hpp) | *(interface)* | Uniform epoll callback contract (`getFd`, `getDesiredEvents`, `handleEvent`, `isTimedOut`, `onTimeout`) |
| [IRequestHandler.hpp](../../include/server/IRequestHandler.hpp) | *(interface)* | Extension hook for `#5` (`onHeadersComplete`, `onBodyChunk`, `onBodyComplete`, `onWriteReady`) |
| [Poller.hpp](../../include/server/Poller.hpp) | [Poller.cpp](../../src/server/Poller.cpp) | Singleton `epoll` wrapper (`open`, `add`, `modify`, `remove`, `wait`, `close`) |
| [ListenSocket.hpp](../../include/server/ListenSocket.hpp) | [ListenSocket.cpp](../../src/server/ListenSocket.cpp) | Non-blocking listening socket grouped by `host:port`, holds associated `ServerConfig*` vhosts, accepts clients |
| [Connection.hpp](../../include/server/Connection.hpp) | [Connection.cpp](../../src/server/Connection.cpp) | Per-client state machine (`READING`, `WRITING`, `CLOSING`), read/write buffers, `queueResponse()`, timeout tracking |
| [Server.hpp](../../include/server/Server.hpp) | [Server.cpp](../../src/server/Server.cpp) | Orchestrates sockets, `Poller`, handler registry, deferred close/delete, timeouts, signals, and clean shutdown |

```mermaid
classDiagram
    class IEventHandler {
        <<interface>>
        +getFd() int
        +getDesiredEvents() uint32_t
        +handleEvent(events) bool
        +isTimedOut(now, timeoutSec) bool
        +onTimeout() void
    }
    class Poller {
        -_epollFd : int
        +getInstance() Poller$
        +open() void
        +add(fd, events) void
        +modify(fd, events) void
        +remove(fd) void
        +wait(outEvents, timeoutMs) int
        +close() void
    }
    class Server {
        -_handlers : map~int,IEventHandler*~
        -_registeredEvents : map~int,uint32_t~
        -_pendingClose : vector~int~
        -_pendingDelete : vector~IEventHandler*~
        +run() void
        +pollOnce(timeoutMs) void
        +registerHandler(handler) void
        +detachHandler(fd) void
        +syncEvents(fd) void
        +shutdown() void
    }
    class ListenSocket {
        -_fd : int
        -_endpoint : string
        -_vhosts : vector~const ServerConfig*~
    }
    class Connection {
        -_fd : int
        -_readBuffer : string
        -_writeBuffer : string
        -_state : State
        +queueResponse(data, closeAfter) void
    }

    IEventHandler <|.. ListenSocket
    IEventHandler <|.. Connection
    Server o-- IEventHandler : owns
    Server ..> Poller : multiplexes
    ListenSocket ..> Server : onAccept()
```

```mermaid
sequenceDiagram
    participant Loop as Server::pollOnce()
    participant Poll as Poller (epoll)
    participant LS as ListenSocket
    participant Conn as Connection

    Loop->>Poll: epoll_wait(events, 1000ms)
    Poll-->>Loop: EPOLLIN on listen fd
    Loop->>LS: handleEvent(EPOLLIN)
    LS->>Loop: onAccept(clientFd, ip, port, this)
    Loop->>Poll: add(clientFd, EPOLLIN)

    Poll-->>Loop: EPOLLIN on client fd
    Loop->>Conn: handleEvent(EPOLLIN) -> recv()
    Conn->>Loop: queueResponse() -> syncEvents(EPOLLIN | EPOLLOUT)
    Poll-->>Loop: EPOLLOUT on client fd
    Loop->>Conn: handleEvent(EPOLLOUT) -> send()
    Conn-->>Loop: returns false when CLOSING & drained
    Loop->>Loop: scheduleClose(fd) -> flushPendingCloses()
    Loop->>Poll: remove(clientFd) then delete Connection
```

---

## 3. Key Design Decisions

- **Virtual-Host Grouping (`Server::initSockets`):** Deduplicates `ServerConfig` entries by `host:port`, creates one `ListenSocket` per unique endpoint, attaches all matching vhosts via `addVirtualHost()`, and logs clickable `Listening on http://<host>:<port> (<server_names>) [fd=<fd>]` entries in config order.
- **On-Demand `EPOLLOUT` (`Server::syncEvents`):** Tracks `_registeredEvents[fd]` and only calls `epoll_ctl(EPOLL_CTL_MOD)` when `getDesiredEvents()` actually changes, avoiding busy-looping when a connection has nothing queued to send.
- **Safe Deferred Destruction:**
  - `scheduleClose(fd)` removes from `Poller`, erases from `_handlers`, and deletes after the current event callback finishes.
  - `detachHandler(fd)` removes from `Poller` and `_handlers` immediately (so callers like `CgiSession` can close pipe fds right away without `EBADF`) while deferring `delete handler` via `_pendingDelete` until `flushPendingCloses()`.
- **Signal Handling & Clean Shutdown:** Uses `std::signal()` (`SIGINT`, `SIGTERM`, `SIG_IGN` for `SIGPIPE`), records the signal number in `volatile sig_atomic_t g_signal`, prints a newline on `SIGINT` before logging `Received SIGINT, shutting down...`, and frees handlers in reverse order before closing `Poller`.
- **Poller Reopenability:** `Poller::open()` allows `Server` instances to be created and torn down repeatedly within unit tests without leaking fds.
- **Current Integration Placeholder:** `Connection::processRequest()` ([Connection.cpp:144-156](../../src/server/Connection.cpp#L144-L156)) currently returns a stub `200 OK` response once `\r\n\r\n` arrives; Module `#5` will replace this with full HTTP/1.1 parsing and `Router`/`FileMethodHandler`/`CgiSession` dispatch.

---

## 4. 42 Compliance & Security

- **Single `epoll` Instance:** `Poller` uses `epoll_create(1)` (not `epoll_create1`) + `fcntl(fd, F_SETFD, FD_CLOEXEC)`.
- **No Forbidden Address/Signal APIs:** `ListenSocket` resolves hosts with `getaddrinfo()` and formats peer IPs using `ntohl()` (no `inet_ntoa`/`inet_addr`/`inet_pton`); `Server` uses `std::signal()` (no `sigaction`/`sigemptyset`).
- **No `errno` After Socket I/O:** `Connection::handleRead()` and `Connection::handleWrite()` treat any `recv()`/`send()` result `<= 0` as close without reading `errno`.
- **Per-fd Exception Isolation & Connection Cap:** `Server::pollOnce()` and `Server::checkTimeouts()` isolate per-fd exceptions via `try/catch` (closing failing non-listener handlers while keeping `ListenSocket` fds alive), reuse a pre-allocated `_events` vector across ticks, and cap active connections at `MAX_CONNECTIONS` (`512`) in `onAccept()` to prevent `EMFILE` fd exhaustion.
- **Hardening Backlog (Issue `#53`):** Keep-alive half-close preservation, `Connection` read-buffer limits / write-backpressure, and `ListenSocket::resolveVirtualHost()` (deferred until `#5` wires `Connection`).

---

## 5. Testing

```sh
make test-server                                       # poller (17) + connection (41) + e2e (10)
make test-valgrind                                     # live server E2E under Valgrind --track-fds=yes (11)
python3 tests/server/test_server.py --timeout ./webserv # includes 60s idle-client timeout test
```

See [evaluation.md](../evaluation.md#server--epoll-6) for peer-evaluation Q&A.
