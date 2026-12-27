# Module #2 — Configuration Parser & Base Utilities

- **Issue:** `#2` (sub-issues `#18`–`#21`, refined in PR `#47`)
- **Owner:** `sklaokli`
- **Test Suite:** [tests/config/test_config.sh](../../tests/config/test_config.sh) (`121` checks, Valgrind clean)

---

## 1. Scope & Boundaries

Parses NGINX-style configuration files (`conf/default.conf`, `conf/eval.conf`) into an immutable `Config` -> `ServerConfig` -> `LocationConfig` model with fail-fast validation before any socket is opened, and provides stateless `Utils` and `Logger` helpers.

| Owned by `#2` | Owned by Other Modules |
| :--- | :--- |
| Lexing (`{`, `}`, `;`, `#` comments, quotes/escapes) with `line:column` tracking | Opening sockets and `bind()` (`#6`) |
| Syntax & semantic validation of all `server` and `location` directives | Runtime `Host` header virtual-host selection (`#5`) |
| Inheritance (`root`, `index`, `client_max_body_size`) and default-server tagging | Checking filesystem paths (`root`, `upload_store`, CGI binaries) (`#7`, `#8`, `#9`) |
| Cross-server conflict detection (duplicate names, unnamed servers, wildcard overlap) | Live config reload (out of scope) |
| CLI options (`-d`/`--debug`, `-t`/`--test`), `Logger`, and `Utils` | HTTP request/response handling (`#5`, `#8`, `#9`) |

---

## 2. Files & Architecture

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| [Config.hpp](../../include/config/Config.hpp) | [Config.cpp](../../src/config/Config.cpp) | `Config::load(path)`, stores `std::vector<ServerConfig>`, tags default server per `host:port`, `dump()` for `--debug` |
| [ConfigParser.hpp](../../include/config/ConfigParser.hpp) | [ConfigParser.cpp](../../src/config/ConfigParser.cpp) | Tokenizer -> Recursive Block AST -> Semantic Validator & Inheritance Resolver |
| [ServerConfig.hpp](../../include/config/ServerConfig.hpp) | [ServerConfig.cpp](../../src/config/ServerConfig.cpp) | Per-`server` settings, `getEndpoint()`, `findLocation(uri)` (longest segment-boundary prefix match) |
| [LocationConfig.hpp](../../include/config/LocationConfig.hpp) | [LocationConfig.cpp](../../src/config/LocationConfig.cpp) | Per-`location` settings, `hasClientMaxBodySize()`, `isMethodAllowed()`, `hasRedirect()`, `hasCgi()` |
| [Utils.hpp](../../include/utils/Utils.hpp) | [Utils.cpp](../../src/utils/Utils.cpp) | `readFile()`, `toString()`, `toInt()`, `normalizePath()`, `join()`, `toLower()`, `trimWhitespace()`, `fileExtension()`, `setNonBlockCloexec()` |
| [Logger.hpp](../../include/utils/Logger.hpp) | [Logger.cpp](../../src/utils/Logger.cpp) | `DEBUG`/`INFO`/`WARN`/`ERROR` logging with `std::localtime()` NULL guard |

```mermaid
flowchart LR
    FILE[".conf File"] --> READ["Utils::readFile()"]
    READ --> TOK["ConfigParser::tokenize()"]
    TOK --> AST["ConfigParser::parseBlocks()"]
    AST --> BUILD["ConfigParser::buildServers()"]
    BUILD --> DEF["Config::load() default tagging"]
    DEF --> OUT["const Config"]
```

```mermaid
classDiagram
    class Config {
        +load(path) Config$
        +getServers() vector~ServerConfig~
        +dump() void
    }
    class ServerConfig {
        -_host : string
        -_port : int
        -_serverNames : vector~string~
        -_clientMaxBodySize : size_t
        -_root : string
        -_index : string
        -_errorPages : map~int,string~
        -_locations : vector~LocationConfig~
        -_isDefault : bool
        +findLocation(uri) const LocationConfig*
    }
    class LocationConfig {
        -_path : string
        -_allowedMethods : vector~string~
        -_root : string
        -_alias : string
        -_index : string
        -_autoindex : bool
        -_redirectCode : int
        -_redirectUrl : string
        -_uploadEnable : bool
        -_uploadStore : string
        -_cgiExt : map~string,string~
        -_clientMaxBodySize : size_t
        -_hasClientMaxBodySize : bool
    }
    Config "1" *-- "1..*" ServerConfig
    ServerConfig "1" *-- "0..*" LocationConfig
```

---

## 3. Key Design Decisions

- **Strict Lexer (`tokenize`):** Rejects embedded NUL bytes (`\0`) everywhere (including inside comments and quotes), supports `'...'` / `"..."` with `\\` and matching-quote escapes, requires delimiter boundaries after closing quotes, and attaches `line:column` to every token.
- **Host/Port & Conflict Validation:** Normalizes `localhost` -> `127.0.0.1`, validates IPv4 octets (`0`–`255`) and ports (`1`–`65535`), ensures `host` matches `listen <host>:<port>`, and rejects wildcard overlap (`0.0.0.0:<port>` combined with a specific IP on the same port).
- **Virtual Host Normalization:** Lowercases `server_name` values at parse time (RFC 9110 case-insensitive `Host`), rejects duplicate names within or across blocks on the same endpoint, and allows at most one unnamed server per endpoint.
- **Location Rules & Inheritance:**
  - Paths must start with `/`, cannot contain `.` or `..` segments, and are deduplicated after normalization.
  - `root` and `alias` are mutually exclusive (`alias` does not inherit `server.root`).
  - `index` rejects empty values, `.`, `..`, `/`, and `\`.
  - `client_max_body_size` supports `K`/`M`/`G` suffixes with `std::size_t` overflow checks; `_hasClientMaxBodySize` distinguishes an explicit `location` `0` (unlimited) from an omitted directive.
  - Rejects duplicate `error_page` codes, duplicate `allow_methods`, duplicate `cgi_ext` extensions, and repeated non-repeatable directives.
  - Requires a non-empty `upload_store` whenever `upload_enable on`.
- **Longest Prefix Match (`ServerConfig::findLocation`):** Matches on segment boundaries (`normUri == normLoc`, `normLoc == "/"`, or `normUri[normLoc.length()] == '/'`) using strict `>` length comparison so `/alias2` never matches `/alias`.

---

## 4. 42 Compliance & Security

- **Strict C++98:** Compiles cleanly under `-Wall -Wextra -Werror -std=c++98 -pedantic` with `std::size_t` (`<cstddef>`) and standard library only.
- **NULL-Safe Timestamps:** `Logger::log()` checks both `std::localtime()` and `std::strftime()`, falling back to `0000-00-00 00:00:00`.
- **Regular-File & Size Guard:** `Utils::readFile()` rejects directories (`S_ISDIR`), non-regular files such as FIFOs/devices (`!S_ISREG`), and files larger than `1 MiB` before opening or reading.

---

## 5. Testing

```sh
make test-config                    # 121 checks under Valgrind (valid + 48 invalid fixtures + /dev/zero)
make test-config DETAILS=1          # Per-fixture input and diagnostic output
./webserv -t -d conf/default.conf   # Validate and dump parsed configuration
```

See [evaluation.md](../evaluation.md#configuration-2) for peer-evaluation Q&A.
