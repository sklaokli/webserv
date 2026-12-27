# Module #8 — URL Router, Static Files, AutoIndex & HttpResponse

- **Issue:** `#8` (merged via PR `#39`, refined in PR `#47`)
- **Owner:** `pkhienko`
- **Test Suite:** [tests/http/test_router.cpp](../../tests/http/test_router.cpp) (`81` checks, Valgrind clean)

---

## 1. Scope & Boundaries

Routes parsed HTTP requests (`method`, `target`) against a `ServerConfig`, producing either a ready-to-serialize `HttpResponse` (`RESPONSE`: static file, `AutoIndex`, redirect, or error page), a CGI dispatch (`CGI_HANDLER` with `PATH_INFO`), or a mutation handoff (`METHOD_HANDLER` for `#9`).

| Owned by `#8` | Owned by Other Modules |
| :--- | :--- |
| Single-pass URL decoding, normalization & `..` traversal rejection | TCP sockets and `epoll` multiplexing (`#6`) |
| Longest prefix location lookup, `allow_methods` (`405` + `Allow`), `return` redirects | Incremental HTTP/1.1 framing & de-chunking (`#5`) |
| `upload_store` / `alias` / `root` resolution & CGI `PATH_INFO` matching | `POST` uploads, `PUT`, `DELETE`, `client_max_body_size` (`#9`) |
| Descriptor-pinned file opens (`O_NOFOLLOW` / `O_NONBLOCK`), `index`, `AutoIndex`, custom error pages | CGI subprocess execution (`#7`) |
| Case-insensitive `MimeTypes` and multi-value `HttpResponse::serialize()` | Cookies & sessions (`#10`) |

---

## 2. Files & Architecture

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| [Router.hpp](../../include/http/Router.hpp) | [Router.cpp](../../src/http/Router.cpp) | `RouteResult`, `Router::route()` overloads, `upload_store`/`alias`/`root`, `matchCgiPath()`, static serving, `Router::error()` |
| [PathResolver.hpp](../../include/http/PathResolver.hpp) | [PathResolver.cpp](../../src/http/PathResolver.cpp) | RAII `FileHandle`, `normalizeTarget()`, `encodePath()`, `escapeHtml()`, `openBeneath()`, `openChild()`, `readRegular()` |
| [AutoIndex.hpp](../../include/http/AutoIndex.hpp) | [AutoIndex.cpp](../../src/http/AutoIndex.cpp) | HTML5 directory listing (dirs first, dotfiles & symlinks omitted, HTML-escaped names, percent-encoded `href`, UTC timestamps) |
| [MimeTypes.hpp](../../include/http/MimeTypes.hpp) | [MimeTypes.cpp](../../src/http/MimeTypes.cpp) | Case-insensitive extension -> `Content-Type` map (`application/octet-stream` fallback, dotfile-safe) |
| [HttpResponse.hpp](../../include/http/HttpResponse.hpp) | [HttpResponse.cpp](../../src/http/HttpResponse.cpp) | `HeaderList` with case-insensitive `setHeader`/`getHeader` + multi-value `addHeader`, status reasons, `serialize(head)` |

```mermaid
flowchart TD
    START["Router::route(method, target, server)"] --> NORM["PathResolver::normalizeTarget()"]
    NORM -->|"400 / 403"| ERR1["Router::error(status)"]
    NORM -->|"200"| LOC["server.findLocation(path) + allow_methods"]
    LOC -->|"disallowed"| E405["405 + Allow header"]
    LOC -->|"return redirect"| R3XX["3xx + Location"]
    LOC -->|"ok"| BASE["Resolve base & relativePath (upload_store / alias / root)"]
    BASE --> CGI{"matchCgiPath() hits cgi_ext?"}
    CGI -->|"GET / HEAD / POST"| RET_CGI["Extract pathInfo -> CGI_HANDLER"]
    CGI -->|"DELETE / PUT / other"| E403C["403 Forbidden"]
    CGI -->|"no"| METH{"GET or HEAD?"}
    METH -->|"no"| RET_MH["METHOD_HANDLER (#9)"]
    METH -->|"yes"| OPEN["PathResolver::openBeneath()"]
    OPEN -->|"error"| ERR2["Router::error(status)"]
    OPEN -->|"directory"| DIR{"Ends with / ?"}
    DIR -->|"no"| R301["301 + trailing / + query"]
    DIR -->|"yes"| IDX["openChild(index) -> CGI_HANDLER / file / AutoIndex / 403"]
    OPEN -->|"regular file"| FILE["Trailing / -> 404; else readRegular() -> 200"]
```

---

## 3. Key Design Decisions

- **Single-Pass Target Normalization ([PathResolver.cpp:58-107](../../src/http/PathResolver.cpp#L58-L107)):** Rejects non-`/` targets, control bytes, `\`, and `#` (`400`), splits query at the first `?`, percent-decodes **once** (so `/%2e%2e/` -> `403`, while `/%2569ndex.html` stays `/%69ndex.html`), collapses `//`/`.` and rejects `..` (`403`).
- **Unified Base Resolution ([Router.cpp:132-143](../../src/http/Router.cpp#L132-L143)):** Checks `upload_store` (when `upload_enable on`), then `alias`, then `root` so `GET`/`HEAD`/`POST`/`PUT`/`DELETE` target the exact same directory.
- **CGI Interception & `PATH_INFO` ([Router.cpp:25-51](../../src/http/Router.cpp#L25-L51), [L146-160](../../src/http/Router.cpp#L146-L160)):** Walks path segments to split `/cgi-bin/script.py/extra` into `path=/cgi-bin/script.py` and `pathInfo=/extra`. Routes `GET`/`HEAD`/`POST` to `CGI_HANDLER` and rejects `DELETE`/`PUT` on CGI scripts with `403` so scripts can never be deleted or overwritten.
- **Descriptor-Pinned Traversal ([PathResolver.cpp:159-202](../../src/http/PathResolver.cpp#L159-L202)):** Opens `base` with `O_DIRECTORY | O_NONBLOCK | O_CLOEXEC`, then opens each child component via `/proc/self/fd/<fd>/<part>` with `O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC`, blocking symlink escapes and FIFO hangs without `realpath`/`lstat`/`openat`/`fstat`.
- **Safe `AutoIndex` ([AutoIndex.cpp:63-129](../../src/http/AutoIndex.cpp#L63-L129)):** Uses RAII `DirectoryHandle`, skips all dotfiles (`entry.name[0] == '.'`), symlinks, FIFOs, and unreadable entries, escapes HTML text (`escapeHtml`) and percent-encodes links (`encodePath`).
- **Case-Insensitive Multi-Value `HttpResponse` ([HttpResponse.cpp:39-175](../../src/http/HttpResponse.cpp#L39-L175)):** Stores `std::vector<std::pair<std::string, std::string> >` so `setHeader()` deduplicates case-insensitively while `addHeader()` preserves multiple headers (e.g. `Set-Cookie`). `serialize(head)` rejects invalid header bytes by throwing `std::runtime_error`, strips duplicate `Content-Length`, omits `Content-Length`/body on `1xx`/`204`/`304`, and suppresses body on `HEAD`.
- **Custom Error Pages ([Router.cpp:73-101](../../src/http/Router.cpp#L73-L101)):** Loads configured `error_page` paths through `normalizeTarget()` + `openBeneath(server.getRoot(), ...)` (blocking symlink escapes) with a built-in HTML fallback.

---

## 4. 42 Compliance & Security

- **Allowed External Symbols:** `open`, `close`, `read`, `stat`, `access`, `opendir`, `readdir`, `closedir`, `errno` — no `realpath`, `lstat`, `readlink`, `openat`, or `fstat`.
- **No `errno` After `read()`:** `PathResolver::readRegular()` returns `500` on `read() < 0` without checking `errno`.
- **Integration Note:** `CgiHandler::validateScript()` (`#7`) validates script targets via `PathResolver::openBeneath()` before `fork()`, `HttpResponse::serialize()` pre-reserves its output buffer to avoid `std::ostringstream` double-copying, and `Server::pollOnce()` catches per-fd exceptions safely.

---

## 5. Testing

```sh
make test-router             # 81 checks under Valgrind (prefix, alias, CGI, traversal, MIME, AutoIndex, HttpResponse, fd leaks)
make test-router DETAILS=1   # Per-check expected / actual breakdown
```

See [evaluation.md](../evaluation.md#router-static-files--autoindex-8) for peer-evaluation Q&A.
