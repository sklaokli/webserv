*This project has been created as part of the 42 curriculum by sklaokli, pkhienko, pibasri.*

# webserv

## Description

`webserv` is a non-blocking HTTP server written in C++98 (without external libraries) for the 42 School curriculum. Its goal is to implement core HTTP server mechanics — listening on multiple `interface:port` endpoints through a single `poll()` loop, serving static websites and directory listings, handling `GET`, `POST`, and `DELETE` requests (including file uploads and chunked bodies), routing via an NGINX-inspired configuration file, and executing CGI scripts.

> **Status:** Configuration loading, parsing, and validation are implemented and tested (`102` checks). The network, HTTP, and CGI layers are not wired up yet (`tests/http/test.sh` and `tests/network/test.sh` are skip stubs exiting `77`).

## Instructions

### Build & Setup

Requires a C++98-compatible compiler (`c++`) and GNU Make. Object and dependency files are generated in `build/`.

```sh
make              # build ./webserv
make DEBUG=1      # build with -g3 -fsanitize=address,undefined
make clean        # remove build/
make fclean       # remove build/ and ./webserv
make -j re        # clean rebuild (parallel-safe)
make setup        # enable git hooks and install clang-format into .venv/
make format       # autoformat all .cpp/.hpp files with clang-format
make format-check # verify formatting without modifying files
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
make test                                  # run active test suites
make test-config                           # run config tests (compact output)
sh tests/config/test.sh --details ./webserv  # run config tests with full output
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
│   ├── config/          # Config, ConfigParser, ServerConfig, LocationConfig
│   └── utils/           # Logger, Utils
├── src/
│   ├── main.cpp
│   ├── config/
│   └── utils/
├── tests/
│   ├── config/          # test.sh, valid/, invalid/
│   ├── http/            # test.sh (stub), requests/, www/
│   └── network/         # test.sh (stub)
├── .clang-format
├── .editorconfig
├── .github/
│   └── workflows/
│       └── ci.yml       # commit, format, build, and sanitizer checks
└── .githooks/
    ├── commit-msg       # Conventional Commits check
    └── pre-commit       # clang-format check on staged C++ files
```

## Conventions

- **C++98:** compiled with `-Wall -Wextra -Werror -std=c++98 -pedantic`.
- **Allowed functions (subject v24.1):** use `epoll_create(1)` instead of `epoll_create1`, `std::remove()` (`<cstdio>`) instead of `unlink()`, `getaddrinfo()` instead of `inet_addr()`/`inet_pton()`, and `signal()` instead of `sigaction()`.
- **Classes & headers:** classes only (no namespaces), `struct`/`class` definitions in headers only, no inline method bodies in headers (except templates), no free functions in class `.cpp` files, and `std::size_t` with `<cstddef>`.
- **Non-instantiable classes:** declare all four special member functions `private` without definitions (e.g. `Utils`, `Logger`).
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

### AI Usage

AI assistance was used for design discussions, code review, refactoring, tooling, and documentation on the following parts of the project:

- **Config & parser (`include/config/`, `src/config/`, `src/utils/`):** reviewing and consolidating the lexer/parser into `ConfigParser` (`Token -> Block -> ServerConfig`), naming cleanup, moving helpers to appropriate classes, and fixing parser edge cases.
- **CLI & tests (`src/main.cpp`, `tests/`):** adding the `-t` / `--test` flag, reorganizing `tests/` into feature folders, and adding invalid config edge-case fixtures.
- **Build, CI & formatting (`Makefile`, `.clang-format`, `.editorconfig`, `.githooks/pre-commit`, `.github/workflows/ci.yml`):** setting up project-local `clang-format==18.1.8`, pre-commit hooks, and GitHub Actions checks.
- **Documentation (`README.md`):** drafting the initial documentation and aligning sections with the subject requirements.

All AI-assisted changes were reviewed, compiled with `-Wall -Wextra -Werror -std=c++98 -pedantic`, and verified against the test suite before merging.
