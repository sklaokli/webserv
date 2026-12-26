*This project has been created as part of the 42 curriculum by sklaokli, pkhienko, pibasri.*

# webserv

## Description

`webserv` is a non-blocking HTTP server written in C++98 (without external libraries) for the 42 School curriculum. Its goal is to implement core HTTP server mechanics — listening on multiple `interface:port` endpoints through a single `epoll` loop, serving static websites and directory listings, handling `GET`, `POST`, and `DELETE` requests (including file uploads and chunked bodies), routing via an NGINX-inspired configuration file, and executing CGI scripts.

> **Status:** Configuration (`119` checks), HTTP routing/static files/autoindex/uploads/`PUT`/`DELETE` (`81` router + `70` upload checks), non-blocking CGI + `Server`/`epoll` session integration (`43` checks), and the `epoll` server networking core (`Poller`, `ListenSocket`, `Connection`, `Server` — `65` checks) are implemented and tested. HTTP request parsing (#5) and final `Connection` wiring remain.

## Instructions

### Build & Setup

Requires a C++98-compatible compiler (`c++`), GNU Make, and `valgrind` (for `make test`). Object and dependency files are generated in `build/`.

```sh
make              # build ./webserv
make DEBUG=1      # build with -g3 -O0 (for gdb / valgrind)
make clean        # remove build/
make fclean       # remove build/ and ./webserv
make -j re        # clean rebuild (parallel-safe)
make setup        # enable git hooks and install clang-format into .venv/
make format       # autoformat all .cpp/.hpp files with clang-format
```

### Usage

```sh
./webserv [-d | --debug] [-t | --test] [config_path]
```

- `config_path` defaults to `conf/default.conf`.
- `-d` / `--debug` enables debug logging (dumps the parsed server and location configuration).
- `-t` / `--test` validates the configuration and exits `0` without starting the server.
- Passing unknown flags, duplicate options, or more than one config path exits with status `1`.

### Tests

```sh
make test                                           # run all active test suites (includes Valgrind checks)
make test DETAILS=1                                 # run all suites with detailed per-check output
make test-config                                    # run config tests (add DETAILS=1 for verbose output)
make test-http                                      # run HTTP unit tests (router + upload)
make test-router                                    # run router, static file, and autoindex tests
make test-upload                                    # run upload and delete tests
make test-cgi                                       # run non-blocking CGI tests
make test-server                                    # run all server tests (poller + connection + e2e)
make test-poller                                    # run epoll Poller unit tests
make test-connection                                # run ListenSocket and Connection unit tests
make test-server-e2e                                # run Server Python integration tests
make test-valgrind                                  # run Server integration tests under Valgrind
```

## Configuration

Nginx-style syntax with `server { ... }` blocks, nested `location <path> { ... }` blocks, `;`-terminated directives, `#` line comments, and single/double-quoted values (`\\` and matching-quote escapes supported). Null bytes and unescaped quotes inside unquoted words are rejected, and syntax and block/directive validation errors report `line:column`.

The first `server` block declared for each `host:port` endpoint is marked as the default server. Only one unnamed `server` block is allowed per endpoint.

### `server` directives

| Directive | Default | Notes |
| --- | --- | --- |
| `listen <[host:]port>` | `8080` | Port `1`–`65535`. `:port` defaults host to `127.0.0.1`. |
| `host <address>` | `127.0.0.1` | `localhost` or IPv4. Must match `listen` host if both are set. |
| `server_name <name...>` | *(none)* | Repeatable. Names must be non-empty and unique per endpoint. |
| `client_max_body_size <size>` | `1048576` | Non-negative integer with optional `K`, `M`, or `G` suffix. |
| `root <path>` | `./www` | Non-empty. |
| `index <file>` | `index.html` | Non-empty. |
| `error_page <code...> <uri>` | *(none)* | Repeatable. Codes `300`–`599`; non-empty URI. |

### `location <path>` directives

`<path>` must start with `/`, is normalized, and must be unique within its `server` block. Directives may appear in any order relative to `server` directives; omitted inheritable values are resolved against the enclosing `server`.

| Directive | Default / Inheritance | Notes |
| --- | --- | --- |
| `allow_methods <method...>` | `GET` | Allowed values: `GET`, `POST`, `DELETE`, `HEAD`, `PUT`. |
| `root <path>` | Inherits `server` | Mutually exclusive with `alias`. Non-empty. |
| `alias <path>` | *(none)* | Mutually exclusive with `root` (does not inherit `server` `root`). Non-empty. |
| `index <file>` | Inherits `server` | Non-empty. |
| `autoindex <on\|off>` | `off` | |
| `client_max_body_size <size>` | Inherits `server` | Same `K`/`M`/`G` syntax as `server`. |
| `return [code] <url>` | *(none)* | Status `300`–`399` (default `302`). Non-empty URL. |
| `upload_enable <on\|off>` | `off` | |
| `upload_store <path>` | *(none)* | Required and non-empty when `upload_enable` is `on`. |
| `cgi_ext <ext> <handler>` | *(none)* | Repeatable. Leading `.` added if omitted; unique extension per location; non-empty extension and handler. |

All non-repeatable directives reject duplicates within the same block.

## Project Structure

```text
.
├── Makefile
├── conf/
│   ├── default.conf
│   └── eval.conf
├── include/
│   ├── cgi/             # CgiHandler, CgiSession
│   ├── config/          # Config, ConfigParser, ServerConfig, LocationConfig
│   ├── http/            # Router, PathResolver, AutoIndex, MimeTypes, HttpResponse, FileMethodHandler, MultipartParser
│   ├── server/          # Poller, ListenSocket, Connection, Server, IEventHandler, IRequestHandler
│   └── utils/           # Logger, Utils
├── src/
│   ├── main.cpp
│   ├── cgi/
│   ├── config/
│   ├── http/
│   ├── server/
│   └── utils/
├── tests/
│   ├── tests.mk         # test targets (included by root Makefile)
│   ├── run_tests.sh     # single test runner and summary reporter
│   ├── common/          # shared C++ TestHarness
│   ├── cgi/             # test_cgi.cpp, fixtures/
│   ├── config/          # test_config.sh, fixtures/ (valid/, invalid/)
│   ├── http/            # test_router.cpp, test_upload.cpp, fixtures/
│   └── server/          # test_poller.cpp, test_connection.cpp, test_server.py, fixtures/
├── .clang-format
├── .editorconfig
├── .github/
│   └── workflows/
│       └── ci.yml       # format, build, and test checks
└── .githooks/
    ├── commit-msg       # Conventional Commits check
    └── pre-commit       # clang-format check on staged C++ files
```

## Conventions

- **C++98:** compiled with `-Wall -Wextra -Werror -std=c++98 -pedantic`.
- **Allowed functions (subject v24.1):** use `epoll_create(1)` instead of `epoll_create1`, `std::remove()` (`<cstdio>`) instead of `unlink()`, `getaddrinfo()`/`ntohl()` instead of `inet_addr()`/`inet_pton()`/`inet_ntoa()`, `std::signal()` instead of `sigaction()`, and only `F_SETFL`/`O_NONBLOCK`/`FD_CLOEXEC` with `fcntl()`.
- **Classes, namespaces & headers:** use `namespace` for stateless utility modules (`Utils`, `Logger`) and `class` for stateful types; keep `struct`/`class` definitions in headers only, no inline method bodies in headers (except templates), and `std::size_t` with `<cstddef>`.
- **Formatting:** defined in `.clang-format` and `.editorconfig` (pinned to `clang-format==18.1.8` in `.venv/` and CI). `make setup` installs it locally into `.venv/` (gitignored, no `sudo`), or override the binary with `CLANG_FORMAT=... make format`.
- **Hooks & commits:** enable `.githooks/` (`pre-commit` checks staged `.cpp`/`.hpp` files when `clang-format` is installed; `commit-msg` enforces Conventional Commits) once after cloning:
  ```sh
  make setup
  ```

## Resources

- [RFC 1945 — Hypertext Transfer Protocol (HTTP/1.0)](https://datatracker.ietf.org/doc/html/rfc1945)
- [RFC 9110 — HTTP Semantics](https://datatracker.ietf.org/doc/html/rfc9110) and [RFC 9112 — HTTP/1.1](https://datatracker.ietf.org/doc/html/rfc9112)
- [RFC 3875 — The Common Gateway Interface (CGI) Version 1.1](https://datatracker.ietf.org/doc/html/rfc3875)
- [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/)
- [NGINX Documentation](https://nginx.org/en/docs/)
- [cppreference (C++98)](https://en.cppreference.com/)
