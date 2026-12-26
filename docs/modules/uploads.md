# Module #9 — File Uploads (`POST`), `PUT` & `DELETE` Handler

- **Issue:** `#9` (merged via PR `#40`, refined in PR `#47`)
- **Owner:** `pkhienko`
- **Depends On:** Module `#8` ([router.md](./router.md))
- **Test Suite:** [tests/http/test_upload.cpp](../../tests/http/test_upload.cpp) (`70` checks, Valgrind clean)

---

## 1. Scope & Boundaries

Extends `Router` (`#8`) via `Router::route(method, target, contentType, body, server)` -> `FileMethodHandler::handle()` to enforce `client_max_body_size` and execute disk-mutating methods (`POST`, `PUT`, `DELETE`) safely with atomic rollback.

| Method | Behavior | Success Status |
| :---: | :--- | :---: |
| **`POST`** | Uploads files into `upload_store` via `multipart/form-data` (multi-file) or `application/octet-stream` (flat filename); rejects overwrites (`409`) | `201 Created` + `Location` |
| **`PUT`** | Creates a new regular file (`O_CREAT \| O_EXCL`) or overwrites an existing regular non-symlink file (`O_TRUNC`) | `201 Created` (new) / `200 OK` (overwrite) |
| **`DELETE`** | Deletes an existing regular file via `std::remove()` on a pinned parent fd; blocks directories, symlinks, and FIFOs (`403`) | `204 No Content` |

---

## 2. Files & Architecture

| Header | Source | Responsibility |
| :--- | :--- | :--- |
| [MultipartParser.hpp](../../include/http/MultipartParser.hpp) | [MultipartParser.cpp](../../src/http/MultipartParser.cpp) | Zero-copy `UploadPart(filename, offset, length)`, `parseParameters()`, `validBoundary()`, `validFilename()`, `parse()` |
| [FileMethodHandler.hpp](../../include/http/FileMethodHandler.hpp) | [FileMethodHandler.cpp](../../src/http/FileMethodHandler.cpp) | `handle()`, `client_max_body_size`, `upload()`, `putFile()`, `deleteFile()`, `writeFile()`/`writeAll()`, `UploadTransaction` |
| [Router.hpp](../../include/http/Router.hpp) | [Router.cpp](../../src/http/Router.cpp) *(L229–233)* | Unified 5-argument `Router::route(...)` entry point delegating to `FileMethodHandler::handle()` |

```mermaid
flowchart TD
    START["FileMethodHandler::handle()"] --> R["Router::route(method, target, server)"]
    R -->|"RESPONSE"| RET1["Return static / error / redirect"]
    R -->|"METHOD_HANDLER or CGI_HANDLER"| LIM{"limit > 0 && body.size() > limit?"}
    LIM -->|"yes"| E413["413 Payload Too Large"]
    LIM -->|"no"| ACT{"action == METHOD_HANDLER?"}
    ACT -->|"no (CGI_HANDLER)"| RET2["Return CGI_HANDLER"]
    ACT -->|"yes"| M{"method"}
    M -->|"POST"| UP["upload() -> 201"]
    M -->|"PUT"| PUT["putFile() -> 201 / 200"]
    M -->|"DELETE"| DEL["deleteFile() -> 204"]
    M -->|"other"| E501["501 Not Implemented"]
```

```mermaid
sequenceDiagram
    participant Caller as Caller
    participant FMH as FileMethodHandler
    participant MP as MultipartParser
    participant TX as UploadTransaction
    participant Disk as Filesystem

    Caller->>FMH: upload(result, contentType, body, server)
    FMH->>MP: parseParameters() & parse() (or octet-stream filename check)
    FMH->>Disk: openBeneath(upload_store) + writableDirectory()
    FMH->>TX: UploadTransaction(directory) (committed = false)
    loop Each UploadPart
        FMH->>Disk: open(dir_fd/name, O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC, 0644)
        alt EEXIST (409) or write error (500)
            FMH->>TX: destructor runs std::remove() on created files
            FMH-->>Caller: 409 / 500 error response
        else Created
            FMH->>Disk: stat(file_fd) S_ISREG -> writeAll(file_fd, 16 KiB chunks)
        end
    end
    FMH->>TX: committed = true
    FMH-->>Caller: 201 Created + Location (+ text/plain list & nosniff if multi-file)
```

---

## 3. Key Design Decisions

- **Body Limit Precedence ([FileMethodHandler.cpp:262-279](../../src/http/FileMethodHandler.cpp#L262-L279)):** Checks `loc->hasClientMaxBodySize()` before falling back to `server.getClientMaxBodySize()`, so `client_max_body_size 0;` on a `location` overrides a non-zero `server` limit as unlimited. Enforced before both `METHOD_HANDLER` and `CGI_HANDLER`.
- **Zero-Copy Binary `MultipartParser` ([MultipartParser.cpp:155-238](../../src/http/MultipartParser.cpp#L155-L238)):**
  - Stores `(offset, length)` slices into `body` (binary-safe with embedded `\0`), caps at `128` parts, caps part header scan window to `16384 + 4` bytes, and advances failed delimiter scans by `+1` to handle overlapping boundaries (e.g. `--a--a--a`).
  - `validFilename()` requires `1–255` chars, rejects leading `.` (dotfiles such as `.env`, `.`, `..`), trailing `.`/space, path separators, control chars, and shell-unsafe characters (`403`).
  - Rejects duplicate part headers, `filename*`, non-identity `Content-Transfer-Encoding` (`base64` -> `415`), duplicate filenames in one request (`409`), and file-less bodies (`400`).
- **Direct Writes & Explicit RAII Rollback ([FileMethodHandler.cpp:45-107](../../src/http/FileMethodHandler.cpp#L45-L107)):**
  - `UploadTransaction(const FileHandle& directory)` explicitly binds directory fd lifetime and removes every file with `created == true` on any failure before commit.
  - `writeFile()` creates with `O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC`, verifies `S_ISREG`, and writes directly via `writeAll()` (`write(fd, ...)` in 16 KiB chunks — no redundant fd open).
  - Multi-file `201 Created` responses emit `Content-Type: text/plain; charset=utf-8` and `X-Content-Type-Options: nosniff`.
- **`PUT` Create vs Overwrite ([FileMethodHandler.cpp:166-224](../../src/http/FileMethodHandler.cpp#L166-L224)):** Attempts atomic `O_CREAT | O_EXCL` first (`201 Created` + `Location` + rollback on write failure); on `EEXIST`, verifies the existing target via `openChild()` (`O_NOFOLLOW`) + `S_ISREG` before opening with `O_TRUNC | O_NOFOLLOW` (`200 OK`).
- **`DELETE` Safety ([FileMethodHandler.cpp:226-259](../../src/http/FileMethodHandler.cpp#L226-L259)):** Uses `result.base` and `result.relativePath` resolved by `Router` (matching `GET`/`HEAD`), rejects trailing `/` on directories (`403`) or files (`404`), pins the parent directory, confirms `S_ISREG` + `writableDirectory()`, and calls `std::remove()` returning `204 No Content`.

---

## 4. 42 Compliance & Security

- **`std::remove()` Instead of `unlink()`:** `unlink()` is absent from the v24.1 allowed external function list; `std::remove()` (`<cstdio>`) is standard C++98 and is only ever called after confirming `S_ISREG`.
- **Allowed External Symbols:** `open`, `write`, `close`, `stat`, `access`, `errno`, and C++98 `std::remove` — zero forbidden symbols, and `writeAll()` never inspects `errno` after `write()`.

---

## 5. Testing

```sh
make test-upload             # 70 checks under Valgrind (limits, raw & multipart uploads, rollback, PUT, DELETE, fd leaks)
make test-upload DETAILS=1   # Per-check expected / actual breakdown
```

See [evaluation.md](../evaluation.md#file-uploads-put--delete-9) for peer-evaluation Q&A.
