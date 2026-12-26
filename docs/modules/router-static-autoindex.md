# Module #8 — URL Router, Static Files & AutoIndex

- **GitHub Issue:** `#8` (`URL Router, Static Files & AutoIndex`, merged via PR `#39`, refined in PR `#47`)
- **Owner:** `pkhienko`
- **Test Suite:** [tests/http/test_router.cpp](../../tests/http/test_router.cpp) (`81` checks, ผ่าน Valgrind 0 leaks)

---

## 1. ภาพรวมและขอบเขตหน้าที่ (Overview & Scope)

โมดูล `#8` รับผิดชอบชั้น **HTTP Request Routing และ Static Content Serving** โดยรับข้อมูล request ที่ parse แล้ว (`method`, `target`) คู่กับ `const ServerConfig&` จาก Config Parser แล้วตัดสินใจว่าจะ:
- สร้าง `HttpResponse` สำเร็จรูปส่งกลับทันที (`RouteResult::RESPONSE`) เช่น ไฟล์ static, หน้า AutoIndex, redirect (`301`/`302`), หรือหน้า error (`400`/`403`/`404`/`405`/`414`/`500`)
- ส่งต่อให้ CGI Engine (`RouteResult::CGI_HANDLER`) เมื่อปลายทางตรงกับ `cgi_ext` ที่ตั้งไว้
- ส่งต่อให้ Method Handler ในโมดูล `#9` (`RouteResult::METHOD_HANDLER`) เมื่อเป็นเมธอดอื่นที่อนุญาต (เช่น `POST`, `DELETE`, `PUT`)

### สิ่งที่โมดูลนี้ทำ และไม่ได้ทำ

| อยู่ในความรับผิดชอบของ `#8` | อยู่นอกขอบเขตของ `#8` (จัดการโดยโมดูลอื่น) |
| :--- | :--- |
| URL decoding ครั้งเดียว + normalization + กัน `..` traversal | การรับ/ส่ง bytes ผ่าน TCP socket และ `epoll` loop (`#6`) |
| จับคู่ `LocationConfig` แบบ longest segment-boundary prefix | Incremental HTTP/1.1 request framing และ de-chunking (`#5`) |
| รองรับทั้ง `root` (NGINX semantics) และ `alias` | การอัปโหลดไฟล์ `POST` และลบไฟล์ `DELETE` (`#9`) |
| ตรวจ `allow_methods` (`405` + `Allow`) และ `return` redirect | การ `fork`/`execve` และ pipe I/O ของ CGI (`#7`) |
| เปิดไฟล์อย่างปลอดภัยกัน symlink/FIFO + อ่านไฟล์ binary | Keep-Alive, connection timeout, และการจัดการ `SIGPIPE` (`#6`) |
| MIME mapping, `index` fallback, custom error page, และ AutoIndex HTML5 | Cookies / Session management (`#10`) |

> [!NOTE]
> โมดูลนี้ **ไม่มี socket I/O และไม่มี `poll`/`epoll` loop ตัวที่สอง** จึงปฏิบัติตามข้อกำหนด Single-`poll()` ของ 42 Webserv subject (v24.1 หน้า 8–9) ซึ่งยกเว้น regular disk files จาก `poll()`

---

## 2. โครงสร้างไฟล์และความสัมพันธ์ระหว่างคลาส (Architecture)

| ไฟล์ Header | ไฟล์ Source | หน้าที่หลัก |
| :--- | :--- | :--- |
| [include/http/Router.hpp](../../include/http/Router.hpp) | [src/http/Router.cpp](../../src/http/Router.cpp) | Pipeline หลักในการ route request, จัดการ `root`/`alias`, redirect, CGI dispatch, static file, index, และ custom error page |
| [include/http/PathResolver.hpp](../../include/http/PathResolver.hpp) | [src/http/PathResolver.cpp](../../src/http/PathResolver.cpp) | RAII `FileHandle`, normalize URL, เปอร์เซ็นต์ encode, HTML escape, เปิดไฟล์แบบ descriptor-pinned กัน symlink/FIFO, และอ่านไฟล์ |
| [include/http/AutoIndex.hpp](../../include/http/AutoIndex.hpp) | [src/http/AutoIndex.cpp](../../src/http/AutoIndex.cpp) | สร้างหน้า HTML5 directory listing (เรียง directory ก่อนไฟล์, escape HTML, percent-encode `href`, เวลา UTC, ขนาดไฟล์ human-readable) |
| [include/http/MimeTypes.hpp](../../include/http/MimeTypes.hpp) | [src/http/MimeTypes.cpp](../../src/http/MimeTypes.cpp) | ตาราง map นามสกุลไฟล์ → `Content-Type` แบบ case-insensitive พร้อมจัดการ dotfile |
| [include/http/HttpResponse.hpp](../../include/http/HttpResponse.hpp) | [src/http/HttpResponse.cpp](../../src/http/HttpResponse.cpp) | โครงสร้าง `HttpResponse`, ตาราง status reason phrases, และ `serialize(bool head)` |

### แผนผังความสัมพันธ์ระหว่างคลาส (Class Diagram)

```mermaid
classDiagram
    class ServerConfig {
        +findLocation(uri) const LocationConfig*
        +getErrorPage(code) string
        +getRoot() string
        +getIndex() string
    }

    class LocationConfig {
        +getPath() string
        +getRoot() string
        +getAlias() string
        +getIndex() string
        +getAutoindex() bool
        +isMethodAllowed(method) bool
        +hasRedirect() bool
        +hasCgi(ext) bool
    }

    class RouteResult {
        +Action action
        +HttpResponse response
        +const LocationConfig* location
        +string path
        +string query
        +string base
        +string relativePath
        +string pathInfo
    }

    class Router {
        +route(method, target, server)$ RouteResult
        +error(status, server)$ HttpResponse
    }

    class PathResolver {
        +normalizeTarget(target, path, query)$ int
        +encodePath(path)$ string
        +escapeHtml(value)$ string
        +openBeneath(base, relative, file, info)$ int
        +openChild(parent, name, file, info)$ int
        +descriptorPath(fd)$ string
        +readRegular(fd, body)$ int
        +filesystemError(error)$ int
    }

    class FileHandle {
        -int _fd
        +get() int
        +reset(fd) void
    }

    class AutoIndex {
        +generate(directoryFd, urlPath, html)$ int
    }

    class MimeTypes {
        +lookup(path)$ string
    }

    class HttpResponse {
        +int status
        +HeaderList headers
        +string body
        +setHeader(name, value) void
        +addHeader(name, value) void
        +removeHeader(name) void
        +hasHeader(name) bool
        +getHeader(name) string
        +getHeaders(name) vector~string~
        +serialize(head) string
        +reason(status)$ string
    }

    ServerConfig "1" *-- "*" LocationConfig
    RouteResult *-- HttpResponse
    RouteResult o-- LocationConfig
    Router ..> ServerConfig : queries
    Router ..> PathResolver : normalizes & opens
    Router ..> AutoIndex : generates listing
    Router ..> MimeTypes : resolves Content-Type
    Router ..> RouteResult : returns
    AutoIndex ..> PathResolver : openChild / encode / escape
    PathResolver ..> FileHandle : pins fd
```

---

## 3. แผนผัง Request Pipeline (`Router::route`)

```mermaid
flowchart TD
    START["Router::route(method, target, server)"] --> M0{"method ว่างไหม?"}
    M0 -->|"ใช่"| E400A["Router::error(400)"]
    M0 -->|"ไม่"| NORM["PathResolver::normalizeTarget(target, path, query)"]
    NORM -->|"400 malformed / 403 .."| ERR1["Router::error(status)"]
    NORM -->|"200 OK"| LOC["server.findLocation(result.path)"]
    LOC --> METH{"allow_methods ผ่านไหม?"}
    METH -->|"ไม่ผ่าน"| E405["Router::error(405) + Allow header"]
    METH -->|"ผ่าน"| RED{"loc->hasRedirect()?"}
    RED -->|"ใช่"| SAFE{"headerSafe(redirectUrl)?"}
    SAFE -->|"ไม่"| E500["Router::error(500)"]
    SAFE -->|"ใช่"| R3XX["คืน status redirect + Location"]
    RED -->|"ไม่"| BASE["คำนวณ base และ relativePath (upload_store / alias / root)"]
    BASE --> CGI1{"matchCgiPath() ตรง cgi_ext?"}
    CGI1 -->|"GET/HEAD/POST"| RET_CGI["แยก pathInfo -> action = CGI_HANDLER"]
    CGI1 -->|"DELETE/PUT/อื่นๆ"| E403C["Router::error(403)"]
    CGI1 -->|"ไม่ตรง"| STATIC{"method เป็น GET หรือ HEAD?"}
    STATIC -->|"ไม่ (POST/DELETE/PUT)"| RET_MH["action = METHOD_HANDLER"]
    STATIC -->|"ใช่"| OPEN["PathResolver::openBeneath(base, relativePath, file, info)"]
    OPEN -->|"status != 200"| ERR2["Router::error(status)"]
    OPEN -->|"200 OK"| ISDIR{"S_ISDIR(info.st_mode)?"}
    ISDIR -->|"ใช่"| SLASH{"path ลงท้าย / ไหม?"}
    SLASH -->|"ไม่"| R301["301 Location: encodePath(path) + / + query"]
    SLASH -->|"ใช่"| OPENIDX["openChild(dirFd, index, indexFile, indexInfo)"]
    OPENIDX -->|"200 + S_ISREG"| IDXC{"index ตรง cgi_ext?"}
    IDXC -->|"ใช่"| RET_CGI2["joinRelative(relativePath, index) -> CGI_HANDLER"]
    IDXC -->|"ไม่"| READIDX["readRegular(indexFile) -> 200 + MimeTypes"]
    OPENIDX -->|"404"| AION{"loc->getAutoindex()?"}
    AION -->|"off"| E403A["Router::error(403)"]
    AION -->|"on"| GENAI["AutoIndex::generate(dirFd, path, body) -> 200 text/html"]
    OPENIDX -->|"200 แต่ไม่ใช่ไฟล์ปกติ / 403"| E403B["Router::error(403)"]
    ISDIR -->|"ไม่ (S_ISREG)"| TSLASH{"path ลงท้าย / ไหม?"}
    TSLASH -->|"ใช่"| E404["Router::error(404)"]
    TSLASH -->|"ไม่"| READF["readRegular(file) -> 200 + MimeTypes + nosniff"]
```

---

## 4. เจาะลึกการทำงานทีละคอมโพเนนต์ (Deep Dive)

### 4.1 `Router` ([Router.hpp](../../include/http/Router.hpp), [Router.cpp](../../src/http/Router.cpp))

#### `RouteResult` ([Router.hpp:7-21](../../include/http/Router.hpp#L7-L21))
- `action`: `RESPONSE`, `METHOD_HANDLER`, หรือ `CGI_HANDLER`
- `response`: `HttpResponse` ที่พร้อม `serialize()` เมื่อ `action == RESPONSE`
- `location`: non-owning pointer ชี้ไปยัง `LocationConfig` ภายใน `ServerConfig` (`ServerConfig` ต้องมีอายุยืนกว่า `RouteResult`)
- `path`, `query`: URL path ที่ผ่านการ normalize แล้ว และ query string (เก็บ `?` นำหน้าถ้ามี)
- `base`, `relativePath`: โฟลเดอร์ฐาน (`upload_store`, `alias`, หรือ `root`) และ path สัมพัทธ์หลังหัก prefix สำหรับส่งให้ static reader, `FileMethodHandler`, หรือ `CgiHandler`
- `pathInfo`: ส่วน path ต่อท้ายหลังชื่อสคริปต์ CGI สำหรับ RFC 3875 `PATH_INFO` (เช่น `/extra/info` จาก `/cgi-bin/script.py/extra/info`)

#### ลำดับการตัดสินใจใน `Router::route()` ([Router.cpp:118-243](../../src/http/Router.cpp#L118-L243))
1. **Normalize ก่อน Routing ([L125-130](../../src/http/Router.cpp#L125-L130))**
   - ตรวจ `normalizeTarget()` เป็นด่านแรกสุดก่อนจับคู่ location และก่อนเช็ก redirect เพื่อไม่ให้ attacker ใช้ redirect route (เช่น `/../move`) กลบความพยายาม traversal
2. **Longest Segment-Boundary Prefix Match ([L131-132](../../src/http/Router.cpp#L131-L132))**
   - ใช้ `ServerConfig::findLocation(result.path)` จาก [src/config/ServerConfig.cpp](../../src/config/ServerConfig.cpp) ซึ่ง normalize ทั้ง URI และ location path แล้วเช็กขอบเขต `/`
   - ตัวอย่าง: config มี `/`, `/alias`, `/alias/deep`:
     - `/alias/deep/x` → จับคู่ `/alias/deep`
     - `/alias` และ `/alias/` → จับคู่ `/alias`
     - `/alias2/page.txt` → **ไม่** หลงไปจับคู่ `/alias` แต่ตกไปที่ `/`
3. **Method Verification (`405 Method Not Allowed`) ([L133-137](../../src/http/Router.cpp#L133-L137))**
   - ถ้า `loc` ไม่อนุญาต `method` (หรือไม่มี `loc` เลยแล้ว `method != "GET"`) จะสร้างหน้า error `405` ผ่าน `Router::error(405, server)` (รองรับ custom `error_page 405`) และแนบ header `Allow:` ที่ประกอบจาก `loc->getAllowedMethods()` ด้วย `allowHeader()` ([L63-72](../../src/http/Router.cpp#L63-L72))
4. **HTTP Redirection (`return`) ([L138-146](../../src/http/Router.cpp#L138-L146))**
   - ตรวจ `headerSafe(loc->getRedirectUrl())` ป้องกัน control char (`< 32`, `127`) ก่อนตั้ง status (`301`/`302`/ฯลฯ) และ header `Location`
5. **`upload_store` vs `alias` vs `root` Path Resolution ([L147-158](../../src/http/Router.cpp#L147-L158))**

| Directive ใน Config | Request URL | `result.base` | `result.relativePath` | ไฟล์จริงที่เปิดบนดิสก์ |
| :--- | :--- | :--- | :--- | :--- |
| `location /upload { upload_enable on; upload_store ./www/uploads; }` | `/upload/item.bin` | `./www/uploads` | `/item.bin` | `./www/uploads/item.bin` (ใช้ร่วมกันทั้ง `GET`/`HEAD`/`POST`/`PUT`/`DELETE`) |
| `location /assets { root ./www; }` | `/assets/theme.css` | `./www` | `/assets/theme.css` | `./www/assets/theme.css` |
| `location /alias { alias /srv/files; }` | `/alias/file.txt` | `/srv/files` | `/file.txt` | `/srv/files/file.txt` |
| `location /alias { alias /srv/files; }` | `/alias` | `/srv/files` | `/` | `/srv/files` (dir → `301 /alias/`) |
| `location / { alias /srv/files; }` | `/file.txt` | `/srv/files` | `/file.txt` | `/srv/files/file.txt` |

6. **CGI Interception & `PATH_INFO` ก่อน Static และ `METHOD_HANDLER` ([L35-61](../../src/http/Router.cpp#L35-L61), [L161-175](../../src/http/Router.cpp#L161-L175))**
   - `matchCgiPath()` เดินเช็กทีละ segment เพื่อจับคู่ `cgi_ext` แม้มี `PATH_INFO` ต่อท้าย (เช่น `/cgi-bin/script.py/extra/info` → `path=/cgi-bin/script.py`, `pathInfo=/extra/info`)
   - สำหรับ `GET`, `HEAD`, `POST` → คืน `CGI_HANDLER`; สำหรับเมธอดอื่น (เช่น `DELETE` หรือ `PUT` บนไฟล์สคริปต์) → ปฏิเสธด้วย **`403 Forbidden`** เพื่อกันไม่ให้ลบหรือเขียนทับสคริปต์ CGI
   - `extension()` ([L11-20](../../src/http/Router.cpp#L11-L20)) กัน hidden dotfile เช่น `/.py` ไม่ให้ถูกมองว่ามีนามสกุล `.py`
7. **Directory Handling & Index Fallback ([L187-235](../../src/http/Router.cpp#L187-L235))**
   - Directory ไม่มี `/` ท้าย URL → `301` ไป `encodePath(result.path) + "/" + result.query` (รักษา query string ครบ)
   - Directory มี `/` ท้าย URL → ลองเปิด `index` (ค่าจาก location → server → fallback `"index.html"`) ด้วย `openChild()`:
     - เจอไฟล์ปกติ (`S_ISREG`): ถ้าตรง `cgi_ext` (เช่น `index.py`) ต่อ `result.relativePath` ด้วย `joinRelative()` (ไม่เกิด `//`) แล้วคืน `CGI_HANDLER`; ไม่งั้นอ่านด้วย `readRegular()`
     - ไม่เจอ (`404`): ถ้า `autoindex on` เรียก `AutoIndex::generate()`, ถ้า `autoindex off` คืน `403`
     - เจอแต่ไม่ใช่ไฟล์ปกติ (เช่น โฟลเดอร์ชื่อ `index.html` หรือ symlink) → คืน `403`
   - ไฟล์ปกติแต่ URL มี `/` ปิดท้าย (เช่น `/index.html/`) → คืน `404`
8. **Custom Error Pages (`Router::error`) ([L88-116](../../src/http/Router.cpp#L88-L116))**
   - รองรับทั้ง `error_page 404 /errors/404.html;` และ `error_page 404 errors/404.html;`
   - โหลดไฟล์ผ่าน `normalizeTarget` + `openBeneath(server.getRoot(), ...)` จึงกัน custom error page ที่เป็น symlink ชี้ออกนอก `root` ได้ด้วย
   - หากโหลดไม่ได้ fallback เป็น HTML มาตรฐาน `<!DOCTYPE html>...<h1>404 Not Found</h1>...`

---

### 4.2 `PathResolver` & `FileHandle` ([PathResolver.hpp](../../include/http/PathResolver.hpp), [PathResolver.cpp](../../src/http/PathResolver.cpp))

#### `FileHandle` — RAII Ownership ([PathResolver.cpp:8-22](../../src/http/PathResolver.cpp#L8-L22))
- เก็บ `int _fd` และปิดอัตโนมัติใน `~FileHandle()` เมื่อหลุด scope
- ปิด copy constructor / assignment operator (C++98 non-copyable idiom) ป้องกัน double-close
- `reset(int fd)` ตรวจ self-reset (`if (_fd == fd) return;`) แล้วปิด fd เก่าก่อนรับ fd ใหม่

#### `normalizeTarget()` Pipeline ([PathResolver.cpp:58-107](../../src/http/PathResolver.cpp#L58-L107))

```mermaid
flowchart LR
    T["Raw target"] --> V1["เช็กขึ้นต้น /, ห้าม control char, \, #"]
    V1 --> Q["แยก query ที่ ? ตัวแรก"]
    Q --> DEC["Percent-decode 1 รอบเท่านั้น + ตรวจ unsafeByte ซ้ำ"]
    DEC --> SEG["แยกด้วย /: เจอ .. -> 403, เจอ . -> ข้าม (trailing=true), เจอว่าง -> ข้าม"]
    SEG --> OUT["ประกอบ canonical path ที่สะอาด"]
```

| ตัวอย่าง Input `target` | ผลลัพธ์ Status | `path` | `query` | เหตุผล |
| :--- | :---: | :--- | :--- | :--- |
| `/assets//./theme.css` | `200` | `/assets/theme.css` | `""` | ยุบ `//` และ `.` |
| `/listing?q=a%20b` | `200` | `/listing` | `?q=a%20b` | แยก query เก็บไว้ครบ |
| `/%69ndex.html` | `200` | `/index.html` | `""` | decode 1 รอบ (`%69` = `'i'`) |
| `/%2569ndex.html` | `200` → หาไฟล์ `404` | `/%69ndex.html` | `""` | decode แค่รอบเดียว ไม่กลายเป็น `index.html` |
| `/../../../../etc/passwd` | `403` | — | — | เจอ segment `..` |
| `/%2e%2e/secret.txt` | `403` | — | — | decode แล้วเป็น `..` |
| `/%2E%2E%2Fsecret.txt` | `403` | — | — | decode แล้วเป็น `/../secret.txt` |
| `/bad%zz`, `/%00`, `/a#frag`, `/back\slash` | `400` | — | — | รูปแบบ target ผิดมาตรฐาน / มี unsafe byte |

#### `openBeneath()` / `openChild()` / `inspect()` — Descriptor-Pinned Traversal ([PathResolver.cpp:44-55](../../src/http/PathResolver.cpp#L44-L55), [L159-202](../../src/http/PathResolver.cpp#L159-L202))

```mermaid
flowchart LR
    BASE["open(base, O_RDONLY | O_DIRECTORY | O_NONBLOCK | O_CLOEXEC)"] --> IN1["inspect(fd): stat(/proc/self/fd/fd)"]
    IN1 --> STEP["วนทีละ segment ใน relative"]
    STEP --> CHK{"safeComponent(part) และชั้นก่อนหน้าเป็น DIR?"}
    CHK -->|"ไม่ปลอดภัย"| E403["403 Forbidden"]
    CHK -->|"ไม่ใช่ DIR"| E404["404 Not Found"]
    CHK -->|"ผ่าน"| OPEN["open(/proc/self/fd/parent_fd/part, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)"]
    OPEN -->|"fd < 0"| MAP["filesystemError(errno)"]
    OPEN -->|"fd >= 0"| IN2["file.reset(fd) -> inspect(fd, info)"]
    IN2 -->|"ผ่านทุก segment"| OK["200 OK (ได้ FileHandle + struct stat)"]
```

- **ทำไมต้องใช้ `/proc/self/fd/<fd>/<part>` + `O_NOFOLLOW`?**
  - โจทย์ 42 Webserv ไม่อนุญาตให้ใช้ `realpath()`, `lstat()`, `readlink()`, `openat()`, `fstat()`
  - การเดินทีละ segment บน Linux ผ่าน `/proc/self/fd/<fd>/<part>` ด้วย `open()` + `O_NOFOLLOW` ใช้เฉพาะฟังก์ชันที่โจทย์อนุญาต และป้องกัน symlink escape (ทั้ง symlink ระดับไฟล์และระดับโฟลเดอร์) ได้โดยไม่พึ่ง string prefix check
  - ตัว `base` เองมาจาก config ของผู้ดูแลระบบ จึงไม่ใส่ `O_NOFOLLOW` (รองรับกรณี `root` ในเครื่องอยู่ใต้ symlink) แต่ทุก segment ใต้ `base` ใส่ `O_NOFOLLOW` เสมอ
- **ตารางแปลง `errno` ใน `filesystemError()` ([PathResolver.cpp:152-157](../../src/http/PathResolver.cpp#L152-L157)):**

| `errno` | HTTP Status | สถานการณ์ |
| :--- | :---: | :--- |
| `ENOENT`, `ENOTDIR` | `404` | ไม่พบไฟล์ หรือมีส่วนประกอบตรงกลางที่ไม่ใช่ directory |
| `EACCES`, `EPERM`, `ELOOP` | `403` | ไม่มีสิทธิ์เข้าถึง หรือชน symlink (`O_NOFOLLOW` คืน `ELOOP`) |
| `ENAMETOOLONG` | `414` | ชื่อไฟล์หรือ path ยาวเกินขีดจำกัดของระบบ |
| อื่นๆ | `500` | ข้อผิดพลาดระบบภายใน |

- **`readRegular()` ([PathResolver.cpp:204-220](../../src/http/PathResolver.cpp#L204-L220))**:
  - ตรวจ `inspect()` และ `S_ISREG` ซ้ำก่อนอ่าน
  - วน `read(fd, buffer, 16384)` แล้ว `body.append(buffer, count)`
  - ถ้า `count < 0` คืน `500` ทันที **โดยไม่เช็ก `errno` หลัง `read()`** ตามข้อห้ามของ 42 subject

---

### 4.3 `AutoIndex` ([AutoIndex.hpp](../../include/http/AutoIndex.hpp), [AutoIndex.cpp](../../src/http/AutoIndex.cpp))

- เปิด directory จาก `directoryFd` ผ่าน `opendir("/proc/self/fd/<fd>")` ห่อใน RAII `DirectoryHandle` (เรียก `closedir()` อัตโนมัติ)
- Normalize `baseUrl` ให้ขึ้นต้นและลงท้าย `/` เสมอ ป้องกัน `size_t` underflow ตอนคำนวณลิงก์ `../`
- วน `readdir()` ข้าม dotfiles ทั้งหมด (`entry.name[0] == '.'` รวมถึง `.`, `..`, `.env`, `.git`) แล้วเรียก `PathResolver::openChild()` ของแต่ละรายการ:
  - รายการที่เป็น symlink, broken symlink, FIFO, หรือไม่มีสิทธิ์อ่าน (`403`/`404`/`414`) จะถูกข้ามไม่แสดงใน listing
- เรียงด้วย `lessEntry()` ([AutoIndex.cpp:29-34](../../src/http/AutoIndex.cpp#L29-L34)): โฟลเดอร์ขึ้นก่อนไฟล์ แล้วเรียงตามตัวอักษร
- ความปลอดภัยของ HTML Output:
  - `<title>`, `<h1>`, และชื่อที่แสดงใน `<a>...</a>` ผ่าน `PathResolver::escapeHtml()` กัน XSS
  - ค่า `href="..."` ผ่าน `PathResolver::encodePath()` ทำให้ไฟล์ที่มีอักขระพิเศษเช่น `a <&"?#%.txt` ถูก encode เป็น `a%20%3C%26%22%3F%23%25.txt` และคลิกเปิดได้จริง (`200 OK`)
- แสดงวันที่แก้ไขแบบ UTC (`%Y-%m-%d %H:%M:%S UTC`) และขนาดไฟล์แบบ human-readable (`B`, `KiB`, `MiB`, `GiB`, `TiB`; โฟลเดอร์แสดง `-`)

---

### 4.4 `MimeTypes` ([MimeTypes.hpp](../../include/http/MimeTypes.hpp), [MimeTypes.cpp](../../src/http/MimeTypes.cpp))

- สร้าง `static const std::map<std::string, std::string>` ครั้งเดียวผ่าน `makeTypes()` รองรับทั้ง HTML, CSS, JS/MJS, JSON, XML, PDF, PNG, JPEG, GIF, SVG, ICO, WebP, AVIF, WOFF/WOFF2/TTF/OTF, MP3/WAV/OGG, MP4/WebM, WASM, ZIP/GZ/TAR
- แปลงนามสกุลเป็นตัวพิมพ์เล็กด้วย `std::tolower(static_cast<unsigned char>(...))`

| ตัวอย่าง `path` | ค่าที่คืนจาก `MimeTypes::lookup()` | เหตุผล |
| :--- | :--- | :--- |
| `/assets/theme.css` | `text/css` | นามสกุล `.css` |
| `/assets/image.PNG` | `image/png` | Case-insensitive |
| `/assets/unknown.blob` | `application/octet-stream` | ไม่อยู่ในตาราง fallback |
| `/v1.0/README` | `application/octet-stream` | `.` อยู่ก่อน `/` |
| `/.html` | `application/octet-stream` | Hidden dotfile (`dot == slash + 1`) |
| `/.hidden.html` | `text/html` | Hidden file ที่มีนามสกุล `.html` |

---

### 4.5 `HttpResponse` ([HttpResponse.hpp](../../include/http/HttpResponse.hpp), [HttpResponse.cpp](../../src/http/HttpResponse.cpp))

- เก็บ headers เป็น `std::vector<std::pair<std::string, std::string> >` (`HeaderList`) พร้อมเมธอด case-insensitive (`setHeader()`, `addHeader()`, `removeHeader()`, `hasHeader()`, `getHeader()`, `getHeaders()`) ([HttpResponse.cpp:39-95](../../src/http/HttpResponse.cpp#L39-L95)):
  - `setHeader()` แทนที่ชื่อเดิมแบบ case-insensitive (กัน header ซ้ำเช่น `content-type` vs `Content-Type`)
  - `addHeader()` เพิ่ม header ซ้ำชื่อได้โดยรักษาลำดับ (รองรับหลาย `Set-Cookie` จาก CGI หรือ `#10`)
- `reason(int code)` ([HttpResponse.cpp:97-155](../../src/http/HttpResponse.cpp#L97-L155)): ครอบคลุม status code มาตรฐาน (`200`, `201`, `202`, `204`, `300`–`308`, `400`–`415`, `500`–`505`)
- `serialize(bool head)` ([HttpResponse.cpp:157-175](../../src/http/HttpResponse.cpp#L157-L175)):
  - ตรวจชื่อและค่า header ทุกตัว (`validHeaderName` / `validHeaderValue`) ถ้ามี `\r`, `\n`, `\0`, `:` ในชื่อ หรือชื่อว่าง จะ `throw std::runtime_error`
  - กรอง `Content-Length` ซ้ำแบบ case-insensitive (`headerNameEquals`) แล้วคำนวณใหม่จาก `body.size()` เองครั้งเดียว
  - สำหรับ `1xx`, `204 No Content`, `304 Not Modified` (`noBody == true`): ไม่ส่งทั้ง `Content-Length` และ `body`
  - สำหรับ `HEAD` (`head == true` และ `!noBody`): ส่ง `Content-Length` เท่าตอน `GET` แต่ไม่ส่ง `body`

---

## 5. ความสอดคล้องกับโจทย์ 42 (v24.1) & External Functions

ผลการตรวจ `nm -u` ของ object files ในโมดูล `#8`:
- **POSIX / External Functions ที่ใช้:** `open`, `close`, `read`, `stat`, `access`, `opendir`, `readdir`, `closedir`, `errno` (ครบตามตาราง External Functions หน้า 7 ของ subject)
- **ไม่มีฟังก์ชันต้องห้าม:** ไม่ใช้ `realpath`, `lstat`, `readlink`, `openat`, `fstat`
- **C++98 Strict:** คอมไพล์ผ่านด้วย `-Wall -Wextra -Werror -std=c++98 -pedantic`
- **No `errno` after `read()`:** `PathResolver::readRegular()` ไม่แตะ `errno` หลัง `read()`

---

## 6. การทดสอบ (Testing & Verification)

เทสทั้งหมดอยู่ใน [tests/http/test_router.cpp](../../tests/http/test_router.cpp) (ใช้ `Config::load` จริง สร้าง temp fixture ใต้ `/tmp` และลบคืนอัตโนมัติ):

| กลุ่มเทส | จำนวนเช็ก | สิ่งที่พิสูจน์ |
| :--- | :---: | :--- |
| `routing_prefix_alias` | 14 | `GET /`, longest segment-boundary prefix (`/alias/deep` ชนะ, `/alias2` ไม่ชน `/alias`), `alias` + `301` เติม `/`, `alias` ที่ `/`, `return 301` |
| `methods_allow_cgi` | 19 | `405` + `Allow` + custom 405, method ว่าง `400`, `POST` delegate `METHOD_HANDLER`, `GET`/`HEAD`/`POST` CGI + CGI `PATH_INFO` + CGI index, บล็อก `DELETE` บน CGI (`403`), dotfile `/.py` ไม่เข้า CGI |
| `security_traversal_perms` | 7 | Traversal 8 แบบ (`../`, `%2e%2e`, `%2E%2E%2F`), malformed target 9 แบบ (`400`), single decode, symlinks & FIFO (`403`/`404`), permissions `0000` / `0600` (`403`) |
| `static_mime_head_errors` | 20 | MIME (`.css`, `.PNG`, `/.html`, `/.hidden.html`), binary `\0`, `HEAD` ไม่มี body แต่ `Content-Length` เท่า `GET`, `index` fallback, directory ชื่อ `index.html` (`403`), `autoindex off` (`403`), `/index.html/` (`404`), directory redirect รักษา query, custom 404 + fallback + symlink escape block |
| `autoindex_and_response` | 20 | HTML5 doctype, parent `../`, human-readable size (`2.0 KiB`), UTC date, HTML escape, symlink & dotfile omitted, percent-encoded `href` คลิกได้ `200`, `HttpResponse` `204`, case-insensitive header overwrite, multi-value `Set-Cookie`, header injection throw |
| `no_fd_leaks` | 1 | รัน 600 routes (`/index.html`, `/listing/`, `/missing`, `/leak`) แล้วนับจำนวน fd เปิดใน `/proc/self/fd` ต้องเท่าเดิม |

```sh
make test-router                   # คอมไพล์และรันผ่าน Valgrind (81 OK, 0 KO)
make test-router DETAILS=1         # ดูรายละเอียด expected / actual ทุกเช็ก
```

---

## 7. คำถามยอดฮิตวัน Evaluation (Q&A)

1. **ทำไมต้อง URL-decode ก่อนตรวจ `..` แต่ห้าม decode สองรอบ?**
   - ถ้าไม่ decode ก่อน `/%2e%2e/etc/passwd` จะผ่านเช็ก `..`; ถ้า decode สองรอบ `/%252e%252e/` จะถูกตีความเป็น `../` ซึ่งผิดมาตรฐาน HTTP
2. **ทำไมต้องเช็ก `hasCgi()` ก่อน `METHOD_HANDLER`?**
   - เพื่อให้ `POST /cgi-bin/script.py` หรือ `POST /directory/youpi.bla` วิ่งเข้า `CGI_HANDLER` แทนที่จะหลุดไปเป็น file upload และกันไม่ให้ `GET` เผลอส่งซอร์สโค้ดสคริปต์ออกไป
3. **ทำไมไม่เช็กแค่ string `fullPath.find(root) == 0` เพื่อกัน traversal?**
   - เพราะ symlink ใต้ `root` มีชื่อ path ขึ้นต้นด้วย `root` แต่ชี้ไป `/etc/passwd` ได้ จึงต้องเดินเปิดทีละชั้นด้วย `O_NOFOLLOW` ผ่าน `/proc/self/fd/<fd>/<part>`
4. **ทำไมต้องใส่ `O_NONBLOCK` ตอนเปิดไฟล์ static?**
   - กันไม่ให้ server ค้างตลอดกาล (violate "never hang indefinitely") หาก path ที่ขอเป็น named pipe (FIFO)
5. **หมายเหตุการเชื่อมต่อกับโมดูลอื่น:**
   - `Router` คืน `CGI_HANDLER` โดยยังไม่เปิดไฟล์สคริปต์ — โมดูล CGI (`#7`) ตรวจสอบความปลอดภัยของไฟล์สคริปต์ผ่าน `CgiHandler::validateScript()` (`PathResolver::openBeneath()`) ก่อน `fork()` เรียบร้อยแล้ว
   - `HttpResponse::serialize()` สามารถ `throw std::runtime_error` เมื่อ header ผิดรูปแบบ — การครอบ per-fd `try/catch` ใน `Server` event loop ติดตามไว้ใน **Issue `#53`** เพื่อทำหลังเชื่อม `#5`
