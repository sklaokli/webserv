# Module #9 — File Uploads, PUT & DELETE Method Handler

- **GitHub Issue:** `#9` (`File Uploads & DELETE Method Handler`, merged via PR `#40`, refined in PR `#47`)
- **Owner:** `pkhienko`
- **Depends On:** Module `#8` ([router-static-autoindex.md](./router-static-autoindex.md))
- **Test Suite:** [tests/http/test_upload.cpp](../../tests/http/test_upload.cpp) (`70` checks, ผ่าน Valgrind 0 leaks)

---

## 1. ภาพรวมและขอบเขตหน้าที่ (Overview & Scope)

โมดูล `#9` ต่อยอดจาก `Router` (`#8`) เพื่อจัดการ HTTP method ที่เปลี่ยนแปลงไฟล์บนดิสก์:
- **`POST` File Uploads**:
  - ตรวจ config (`upload_enable`, `upload_store`) และบังคับเพดานขนาดข้อมูล (`client_max_body_size` → `413 Payload Too Large` พร้อมรองรับ `0` ที่ระดับ `location` เพื่อ override ค่าของ `server`)
  - รองรับการอัปโหลด **2 รูปแบบ**:
    1. **`multipart/form-data`** (จาก `<form>` ของ browser หรือ `curl -F`) — รองรับหลายไฟล์ใน request เดียว, ข้ามฟิลด์ข้อความธรรมดา, รักษาข้อมูล binary 100%
    2. **Raw binary (`application/octet-stream`)** — ใช้ชื่อไฟล์จากส่วนท้ายของ URL (flat storage)
  - เขียนไฟล์แบบ binary โดยตรงผ่าน `write(fd, ...)` บน descriptor ที่เปิดด้วย `O_CREAT | O_EXCL | O_NOFOLLOW`, ป้องกันการเขียนทับไฟล์เดิม (`409 Conflict`), และมี **RAII Rollback Transaction** (`UploadTransaction`) ลบไฟล์ที่เพิ่งสร้างทิ้งหากอัปโหลดหลายไฟล์แล้วล้มเหลวกลางคัน
- **`PUT` File Create / Overwrite**:
  - สร้างไฟล์ใหม่ด้วย `O_CREAT | O_EXCL | O_NOFOLLOW` คืน **`201 Created`** พร้อม `Location` (พร้อม `UploadTransaction` rollback หากเขียนพลาด)
  - หากมีไฟล์เดิมอยู่แล้ว ตรวจว่าเป็น regular non-symlink file ก่อนเปิดด้วย `O_TRUNC | O_NOFOLLOW` เขียนทับและคืน **`200 OK`** (ปฏิเสธ dotfile, directory, และ trailing `/` ด้วย `403`)
- **`DELETE` File Removal**:
  - ใช้ `result.base` และ `result.relativePath` ที่ `Router` resolve ไว้แล้ว (รองรับทั้ง `upload_store` และ `root`/`alias` ให้ตรงกับ `GET`/`HEAD`)
  - ตรวจว่ามีไฟล์อยู่จริง (`openChild` → ไม่พบคืน `404`), ป้องกันการลบ directory, symlink, และ FIFO (`403 Forbidden`)
  - ลบไฟล์อย่างปลอดภัยด้วย `std::remove()` (`<cstdio>` มาตรฐาน C++98) และคืน **`204 No Content`**

---

## 2. โครงสร้างไฟล์ (Files)

| ไฟล์ Header | ไฟล์ Source | หน้าที่หลัก |
| :--- | :--- | :--- |
| [include/http/MultipartParser.hpp](../../include/http/MultipartParser.hpp) | [src/http/MultipartParser.cpp](../../src/http/MultipartParser.cpp) | `UploadPart(filename, offset, length)`, แกะ `Content-Type` / `Content-Disposition` parameters, ตรวจ boundary & filename, และสแกน boundary แยกช่วงข้อมูลไฟล์ |
| [include/http/FileMethodHandler.hpp](../../include/http/FileMethodHandler.hpp) | [src/http/FileMethodHandler.cpp](../../src/http/FileMethodHandler.cpp) | `FileMethodHandler::handle()`, บังคับ `client_max_body_size`, `upload()`, `putFile()`, `writeFile()`/`writeAll()`, `UploadTransaction` (rollback), และ `deleteFile()` |
| [include/http/Router.hpp](../../include/http/Router.hpp) *(L29–34)* | [src/http/Router.cpp](../../src/http/Router.cpp) *(L245–250)* | เพิ่ม overload `Router::route(method, target, contentType, body, server)` เพื่อเป็นจุดเข้าหลักจุดเดียวสำหรับ caller |

---

## 3. แผนผังการทำงาน (Diagrams)

### 3.1 ภาพรวมการ Dispatch (`FileMethodHandler::handle`)

```mermaid
flowchart TD
    START["Router::route(method, target, contentType, body, server)"] --> FMH["FileMethodHandler::handle()"]
    FMH --> R3["Router::route(method, target, server)"]
    R3 --> ACT{"result.action == RESPONSE?"}
    ACT -->|"ใช่ (GET/HEAD/400/403/404/405/301)"| RET1["คืน result ทันที"]
    ACT -->|"ไม่ (METHOD_HANDLER หรือ CGI_HANDLER)"| LIM{"limit > 0 และ body.size() > limit?"}
    LIM -->|"ใช่"| E413["413 Payload Too Large"]
    LIM -->|"ไม่"| MH{"action == METHOD_HANDLER?"}
    MH -->|"ไม่ (CGI_HANDLER)"| RET2["คืน CGI_HANDLER (ผ่าน limit แล้ว)"]
    MH -->|"ใช่"| M{"method คืออะไร?"}
    M -->|"POST"| UP["upload()"]
    M -->|"PUT"| PUT["putFile()"]
    M -->|"DELETE"| DEL["deleteFile()"]
    M -->|"อื่นๆ"| E501["501 Not Implemented"]
```

### 3.2 ลำดับการทำงานของ `POST` Upload และ RAII Rollback (`sequenceDiagram`)

```mermaid
sequenceDiagram
    participant Caller as Server / Caller
    participant FMH as FileMethodHandler
    participant MP as MultipartParser
    participant PR as PathResolver
    participant TX as UploadTransaction
    participant Disk as Filesystem

    Caller->>FMH: upload(result, contentType, body, server)
    FMH->>FMH: ตรวจ upload_enable && !upload_store.empty() (403)
    FMH->>MP: parseParameters(contentType, media, params)
    alt media == multipart/form-data
        FMH->>MP: parse(body, params["boundary"], parts)
        MP-->>FMH: vector of UploadPart (filename, offset, length)
    else media == application/octet-stream
        FMH->>FMH: locationSuffix() + validFilename() -> 1 UploadPart
    else media อื่น
        FMH-->>Caller: 415 Unsupported Media Type
    end
    FMH->>PR: openBeneath(upload_store, "") + writableDirectory()
    PR-->>FMH: directory FileHandle (pinned fd)
    FMH->>TX: สร้าง UploadTransaction (committed = false)
    FMH->>FMH: เตรียม response 201 Created + Location ก่อนแตะดิสก์
    loop แต่ละ UploadPart
        FMH->>Disk: open(/proc/self/fd/dir_fd/name, O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC, 0644)
        alt EEXIST (ไฟล์ซ้ำ -> 409) หรือเขียนพลาด (500)
            FMH->>TX: return failure(...) -> เรียก ~UploadTransaction()
            TX->>Disk: std::remove() ลบทุกไฟล์ที่ created == true
            FMH-->>Caller: 409 / 500 error response
        else สร้างสำเร็จ
            FMH->>Disk: stat(/proc/self/fd/file_fd) เช็ก S_ISREG
            FMH->>Disk: writeAll(file_fd) เขียนตรงทีละ 16 KiB จาก body.data() + offset
        end
    end
    FMH->>TX: transaction.committed = true
    FMH-->>Caller: 201 Created + Location header
```

### 3.3 แผนผังความปลอดภัยของ `DELETE` (`deleteFile`)

```mermaid
flowchart TD
    D0["deleteFile(result, server)"] --> BASE["ใช้ result.base & result.relativePath ที่ Router resolve แล้ว (upload_store / alias / root)"]
    BASE --> TS{"relative ว่าง หรือลงท้าย /?"}
    TS -->|"ใช่"| O1["openBeneath(base, relative)"]
    O1 -->|"200 + S_ISDIR"| E403A["403 Forbidden (ห้ามลบ directory)"]
    O1 -->|"200 + S_ISREG หรือ 404"| E404A["404 Not Found"]
    O1 -->|"error อื่น"| EOTHER["คืน status นั้น"]
    TS -->|"ไม่"| SPLIT["แยก parent และ name; ตรวจ validFilename(name)"]
    SPLIT -->|"ไม่ผ่าน"| E403B["403 Forbidden"]
    SPLIT -->|"ผ่าน"| OP["openBeneath(base, parent) -> pin parent dir_fd"]
    OP -->|"!= 200"| ERR1["error(status)"]
    OP -->|"200"| OC["openChild(dir_fd, name) (O_NOFOLLOW)"]
    OC -->|"!= 200 (404 missing / 403 symlink)"| ERR2["error(status)"]
    OC -->|"200"| REG{"S_ISREG(info.st_mode)?"}
    REG -->|"ไม่ (directory / FIFO)"| E403C["403 Forbidden"]
    REG -->|"ใช่"| WR{"writableDirectory(dir_fd)?"}
    WR -->|"ไม่"| E403D["403 Forbidden"]
    WR -->|"ใช่"| RM["std::remove(/proc/self/fd/dir_fd/name)"]
    RM -->|"สำเร็จ (0)"| OK204["204 No Content (ไม่มี Content-Length/body)"]
    RM -->|"ผิดพลาด"| ERR3["EISDIR -> 403 / filesystemError(errno)"]
```

---

## 4. เจาะลึกการทำงานทีละคอมโพเนนต์ (Deep Dive)

### 4.1 `MultipartParser` ([MultipartParser.hpp](../../include/http/MultipartParser.hpp), [MultipartParser.cpp](../../src/http/MultipartParser.cpp))

#### โครงสร้าง Wire Format ของ `multipart/form-data`
```text
Header:
  Content-Type: multipart/form-data; boundary=----WebKitFormBoundaryABC

Body:
  ------WebKitFormBoundaryABC\r\n                           <-- marker ("--" + boundary)
  Content-Disposition: form-data; name="note"\r\n           <-- text field (ไม่มี filename -> ข้าม)
  \r\n
  hello\r\n
  ------WebKitFormBoundaryABC\r\n
  Content-Disposition: form-data; name="file"; filename="photo.png"\r\n
  Content-Type: image/png\r\n
  \r\n                                                      <-- headerEnd (dataStart = headerEnd + 4)
  <raw binary bytes ของ photo.png ... อาจมี \0, \r\n>       <-- UploadPart("photo.png", dataStart, dataEnd - dataStart)
  \r\n------WebKitFormBoundaryABC--\r\n                     <-- delimiter ("\r\n" + marker) + "--" (final = true)
```

#### หลักการออกแบบสำคัญ
1. **Zero-Copy Binary Offsets (`UploadPart`) ([MultipartParser.hpp:9-15](../../include/http/MultipartParser.hpp#L9-L15))**
   - เก็บเฉพาะ `filename`, `offset`, `length` ชี้ไปใน `const std::string& body` เดิม
   - ไม่ copy เนื้อไฟล์ซ้ำในหน่วยความจำ และไม่แปลง character encoding ทำให้ไฟล์ binary (PNG, JPEG, PDF, ZIP ที่มี `\0` byte) ไม่เสียหายแม้แต่ byte เดียว
2. **`parseParameters()` ([MultipartParser.cpp:91-165](../../src/http/MultipartParser.cpp#L91-L165))**
   - ใช้แกะทั้ง `Content-Type` และ `Content-Disposition`
   - จำกัดความยาว header ไม่เกิน `8192` bytes, ปฏิเสธ control chars (`< 32` ยกเว้น `\t`, และ `127`)
   - รองรับค่าแบบ token และ quoted-string (`"..."`):
     - ยอมรับ strict quoted-pair เฉพาะ `\"` และ `\\` (ปฏิเสธ escape ที่คลุมเครือเช่น `\b` ด้วย `400`)
   - รองรับ `;` ปิดท้าย (เช่น `multipart/form-data; boundary=abc; `)
   - ปฏิเสธ parameter ซ้ำด้วย `parameters.insert(...).second` (`400`)
3. **การตรวจสอบ `validBoundary()` และ `validFilename()` ([MultipartParser.cpp:167-199](../../src/http/MultipartParser.cpp#L167-L199))**

| ฟังก์ชัน | เงื่อนไขที่ยอมรับ | สิ่งที่ถูกปฏิเสธ |
| :--- | :--- | :--- |
| `validBoundary()` | ความยาว `1–70` ตัวอักษร, อักขระ RFC 2046 (`a-z A-Z 0-9 '()+_,-./:=? `), ห้ามลงท้าย space | ว่าง, ยาว > 70, ลงท้าย space, อักขระนอก RFC (`400`) |
| `validFilename()` | ความยาว `1–255` ตัวอักษร, ชื่อไฟล์แบนระดับเดียว (รองรับช่องว่างตรงกลาง เช่น `my photo (1).png`) | ว่าง, ยาว > 255, ขึ้นต้นด้วย `.` (dotfiles เช่น `.env`, `.`, `..`), ลงท้าย `.` หรือ space, มี `/ \ : " < > \| ? *`, หรือ control char (`403`) |

4. **`parsePartHeaders()` ([MultipartParser.cpp:52-88](../../src/http/MultipartParser.cpp#L52-L88))**
   - ตรวจรูปแบบ `Key: Value` ของทุกบรรทัดใน part header และกัน header ซ้ำ (`400`)
   - บังคับต้องมี `Content-Disposition: form-data` ที่มี `name` ไม่ว่าง และไม่อนุญาต `filename*` (`400`)
   - ถ้ามี `Content-Transfer-Encoding`:
     - ยอมรับ identity encoding (`binary`, `8bit`, `7bit`)
     - ปฏิเสธ encoding ที่ต้อง decode (`base64`, `quoted-printable`) ด้วย **`415 Unsupported Media Type`**
   - ถ้าไม่มี `filename` หรือ `filename=""` (เช่น text input หรือ `<input type="file">` ที่ผู้ใช้ไม่ได้เลือกไฟล์) → ตั้ง `hasFile = false` แล้วข้ามอย่างปลอดภัย
   - ถ้ามี `filename` แต่ไม่ผ่าน `validFilename()` → คืน **`403 Forbidden`**
5. **`parse()` & `delimiterEnd()` ([MultipartParser.cpp:37-50](../../src/http/MultipartParser.cpp#L37-L50), [L203-251](../../src/http/MultipartParser.cpp#L203-L251))**
   - จำกัดจำนวน part สูงสุด `128` parts และจำกัดหน้าต่างการสแกน `\r\n\r\n` ของ part header ไม่เกิน `16384 + 4` bytes (`16 KiB`) ก่อนค้นหา ป้องกันการสแกน body ขนาดใหญ่โดยเปล่าประโยชน์
   - เมื่อค้นหา `marker` หรือ `delimiter` แล้วไม่ผ่าน `delimiterEnd()` จะเลื่อนหาต่อจาก **`pos + 1`** / **`dataEnd + 1`** (ไม่ใช่ข้ามทีละความยาว marker) เพื่อป้องกันกรณี pattern ซ้อนทับกัน เช่น boundary คือ `a--a` และข้อมูลมี `--a--a--a` แล้วเผลอข้าม boundary จริง
   - ใช้ `std::set<std::string> names` กันชื่อไฟล์ซ้ำภายใน request เดียวกัน (`409 Conflict`)
   - ถ้าแกะจบแล้ว `files.empty()` (มีแต่ text field ไม่มีไฟล์เลย) คืน **`400`**

---

### 4.2 `FileMethodHandler` ([FileMethodHandler.hpp](../../include/http/FileMethodHandler.hpp), [FileMethodHandler.cpp](../../src/http/FileMethodHandler.cpp))

#### 1. `FileMethodHandler::handle()` ([FileMethodHandler.cpp:273-292](../../src/http/FileMethodHandler.cpp#L273-L292))
- เรียก `Router::route(method, target, server)` เป็นขั้นตอนแรกเพื่อ normalize URL, เลือก location, ตรวจ `allow_methods`, จัดการ redirect และ `GET`/`HEAD`
- บังคับ **`client_max_body_size`** (`413 Payload Too Large`) โดยเช็ก `loc->hasClientMaxBodySize()` ก่อน fallback ไป `server.getClientMaxBodySize()` (จึงรองรับ `client_max_body_size 0;` ใน `location` เพื่อยกเว้นเพดานของ `server` ได้จริง) ก่อนแยกส่งทั้ง `CGI_HANDLER` และ `METHOD_HANDLER`:
  - `POST /small/over.bin` (เกิน `100` bytes) → `413`
  - `POST /cgi-bin/run.py` (เกิน `client_max_body_size`) → `413`
  - `POST /cgi-bin/run.py` (ไม่เกิน limit) → ส่งต่อ `CGI_HANDLER`
- Dispatch เมธอดที่เหลือ: `POST` → `upload()`, `PUT` → `putFile()`, `DELETE` → `deleteFile()`, อื่นๆ → `501 Not Implemented`

#### 2. `upload()`, `writeFile()` และ `writeAll()` ([FileMethodHandler.cpp:45-161](../../src/http/FileMethodHandler.cpp#L45-L161))
- **Config Guard**: ถ้า `!loc || !loc->getUploadEnable() || loc->getUploadStore().empty()` → คืน **`403 Forbidden`**
- **Raw Binary Upload (`application/octet-stream`)**:
  - ใช้ `locationSuffix(*loc, result.path)` ([L20-30](../../src/http/FileMethodHandler.cpp#L20-L30)) ตัด prefix ของ location ออกอย่างปลอดภัย (รองรับทั้ง `location /uploads` และ `location /`)
  - ลบ `/` นำหน้า 1 ตัว แล้วตรวจด้วย `MultipartParser::validFilename()` — บังคับ flat storage ดังนั้น `/uploads/` (ว่าง), `/uploads/.hidden` (dotfile), และ `/uploads/sub/a.bin` (มี `/`) จะถูกปฏิเสธด้วย **`403`**
- **Directory Pinning & Permission Check**:
  - เปิด `upload_store` ด้วย `PathResolver::openBeneath()` แล้วตรวจสิทธิ์เขียนด้วย `writableDirectory()` (`S_ISDIR`, มี write bit, และ `access(..., W_OK | X_OK) == 0`)
- **Atomic Multi-File Rollback (`UploadTransaction`) ([L64-88](../../src/http/FileMethodHandler.cpp#L64-L88))**:
  - รับ `const FileHandle& directory` ใน constructor เพื่อผูกอายุของ directory fd ให้ชัดเจน (`directoryPrefix()` อ้างอิง `_directory`)
  - เตรียมรายชื่อไฟล์ทั้งหมดและสร้าง `HttpResponse(201)` พร้อม `Location:` ให้เสร็จก่อนเริ่มเขียนลงดิสก์
  - หากไฟล์ที่ 2 ชนไฟล์ที่มีอยู่แล้ว (`409`) หรือเขียนพลาดระหว่างทาง เมื่อฟังก์ชัน `return failure(...)` destructor ของ `UploadTransaction` จะเห็น `committed == false` และลบไฟล์ที่เพิ่งสร้างก่อนหน้าทั้งหมดด้วย `std::remove()` โดยไม่แตะไฟล์เก่าที่มีอยู่เดิม
- **Safe File Creation (`writeFile` + `writeAll`) ([L45-55](../../src/http/FileMethodHandler.cpp#L45-L55), [L90-107](../../src/http/FileMethodHandler.cpp#L90-L107))**:
  - สร้างไฟล์ด้วย `open("/proc/self/fd/<dir_fd>/<filename>", O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644)`:
    - `O_CREAT | O_EXCL`: รับประกันสร้างไฟล์ใหม่แบบ atomic — ถ้ามีไฟล์ชื่อนี้อยู่แล้วได้ `EEXIST` → **`409 Conflict`**
    - `O_NOFOLLOW`: ป้องกัน symlink attack
  - ตรวจ `stat("/proc/self/fd/<file_fd>", &info)` ยืนยัน `S_ISREG`
  - เขียนข้อมูลลง `fd` โดยตรงด้วย `writeAll()` (`write(fd, ...)` ทีละสูงสุด `16384` bytes โดยไม่เปิด fd ซ้ำและไม่ตรวจ `errno` หลัง `write()`)
- **Response Format**:
  - สถานะ **`201 Created`**
  - Header `Location`: URL ที่ percent-encode แล้วผ่าน `uploadUrl(*loc, parts[0].filename)` (เช่น `/uploads/my%20photo%20%281%29.png`)
  - กรณีอัปโหลดหลายไฟล์พร้อมกัน: เพิ่ม `Content-Type: text/plain; charset=utf-8`, `X-Content-Type-Options: nosniff` และใส่รายการ URL ทุกไฟล์ (1 URL ต่อบรรทัด) ใน `body`

#### 3. `putFile()` ([FileMethodHandler.cpp:163-228](../../src/http/FileMethodHandler.cpp#L163-L228))
- ปฏิเสธ path ว่าง, ลงท้าย `/`, หรือชื่อไฟล์ที่ไม่ผ่าน `validFilename()` (รวม dotfiles) ด้วย **`403 Forbidden`**
- Pin โฟลเดอร์แม่ด้วย `PathResolver::openBeneath()` และตรวจ `writableDirectory()`
- ลองสร้างไฟล์ใหม่แบบ atomic ด้วย `O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC`:
  - สำเร็จ → เขียนผ่าน `writeAll()` ภายใต้ `UploadTransaction` (rollback หากเขียนพลาด) แล้วคืน **`201 Created`** พร้อม `Location`
  - ชน `EEXIST` → เปิดตรวจด้วย `PathResolver::openChild()` (`O_NOFOLLOW`) ยืนยัน `S_ISREG` (กันการเขียนทับ symlink/directory/FIFO ด้วย `403`) แล้วเปิด `O_WRONLY | O_TRUNC | O_NOFOLLOW | O_CLOEXEC` เขียนใหม่และคืน **`200 OK`**

#### 4. `deleteFile()` ([FileMethodHandler.cpp:230-270](../../src/http/FileMethodHandler.cpp#L230-L270))
- **ใช้ `result.base` และ `result.relativePath` จาก `Router` โดยตรง:** เพราะ `Router` resolve `upload_store` / `alias` / `root` ไว้จุดเดียวแล้ว ทำให้ `GET`, `HEAD`, `POST`, `PUT`, และ `DELETE` ชี้ไฟล์เดียวกันเสมอ
- **การกันลบ Directory และ Path Edge Cases**:
  - URL ลงท้าย `/` (เช่น `DELETE /uploads/`, `DELETE /uploads/sub/`, `DELETE /uploads/keep.txt/`): เปิดเช็กด้วย `openBeneath()` → ถ้าเป็น directory คืน **`403`**, ถ้าเป็นไฟล์ปกติหรือไม่มีอยู่คืน **`404`**
  - URL ไม่ลงท้าย `/`: แยก `parent` และ `name`, ตรวจ `validFilename(name)`, pin โฟลเดอร์แม่ด้วย `openBeneath()`, เปิดเป้าหมายด้วย `openChild()` (ไม่เจอ → `404`, symlink → `403`), ตรวจ `S_ISREG` (directory ที่ไม่มี `/` เช่น `/uploads/sub` หรือ FIFO → **`403`**), และตรวจ `writableDirectory()` บนโฟลเดอร์แม่
- **การลบไฟล์ด้วย `std::remove()`**:
  - เรียก `std::remove("/proc/self/fd/<dir_fd>/<name>")` แล้วคืน **`204 No Content`** (ซึ่ง `HttpResponse::serialize()` จะไม่ส่ง `Content-Length` และไม่มี body ตาม RFC 9110)

---

## 5. ตารางสรุป HTTP Status Codes ของโมดูล #9

| Status | Reason | เงื่อนไขที่คืนค่านี้ |
| :---: | :--- | :--- |
| **`200`** | OK | เขียนทับไฟล์เดิมด้วย `PUT` สำเร็จ |
| **`201`** | Created | อัปโหลดไฟล์ด้วย `POST` หรือสร้างไฟล์ใหม่ด้วย `PUT` สำเร็จ พร้อม header `Location:` |
| **`204`** | No Content | ลบไฟล์ด้วย `DELETE` สำเร็จ (ไม่มี `Content-Length` และไม่มี body) |
| **`400`** | Bad Request | `Content-Type` ว่าง/ผิดรูปแบบ, multipart ไม่มี boundary, boundary ผิด, ไม่มี part ไฟล์เลย, header ผิดรูปแบบ |
| **`403`** | Forbidden | `upload_enable off`, `upload_store` ว่าง/เขียนไม่ได้, ชื่อไฟล์มี traversal/dotfile/อักขระต้องห้าม, พยายาม `PUT`/`DELETE` directory/symlink/FIFO หรือในโฟลเดอร์ read-only |
| **`404`** | Not Found | `upload_store` ไม่มีอยู่จริง, `DELETE` ไฟล์ที่ไม่มีอยู่จริง, หรือ `DELETE /uploads/file.txt/` (ไฟล์ปกติที่มี `/` ปิดท้าย) |
| **`405`** | Method Not Allowed | `POST`/`PUT`/`DELETE` ใน location ที่ไม่ได้อนุญาตใน `allow_methods` (พร้อม header `Allow:`) |
| **`409`** | Conflict | อัปโหลด `POST` ชนไฟล์ที่มีชื่อเดียวกันอยู่แล้วบนดิสก์ (`EEXIST`) หรือชื่อไฟล์ซ้ำกันภายใน multipart เดียวกัน (พร้อม rollback) |
| **`413`** | Payload Too Large | `body.size() > client_max_body_size` (ทั้ง upload, `PUT`, และ `POST` CGI) |
| **`415`** | Unsupported Media Type | `Content-Type` ไม่ใช่ `multipart/form-data` / `application/octet-stream` หรือ part ใช้ `Content-Transfer-Encoding` ที่ไม่ใช่ identity (เช่น `base64`) |
| **`500`** | Internal Server Error | I/O error ระหว่างเขียนไฟล์หรือข้อผิดพลาดระบบอื่นๆ |
| **`501`** | Not Implemented | เมธอดที่ผ่าน `Router` มาถึง `METHOD_HANDLER` แต่นอกเหนือจาก `POST`/`PUT`/`DELETE` |

---

## 6. ความสอดคล้องกับโจทย์ 42 (v24.1) & External Functions

- **ทำไมใช้ `std::remove()` แทน `unlink()`?**
  - ตาราง External Functions ใน `en.subject.pdf` หน้า 7 (v24.1) **ไม่มี `unlink`** แต่ `std::remove()` อยู่ใน `<cstdio>` มาตรฐาน C++98 (และใน [README.md](../../README.md) ระบุเป็นข้อตกลงของทีม)
  - แม้บน POSIX `std::remove()` จะลบโฟลเดอร์ว่างได้ แต่โค้ดเราตรวจ `S_ISREG(info.st_mode)` บล็อก directory (`403`) ก่อนเรียก `std::remove()` เสมอ และในการ rollback `UploadTransaction` จะลบเฉพาะไฟล์ปกติที่เราเพิ่งสร้างด้วย `O_CREAT | O_EXCL` เท่านั้น
- **External symbols (`nm -u` ของ `FileMethodHandler.o` + `MultipartParser.o`):** ใช้เฉพาะ `open`, `write`, `close`, `stat`, `access`, `errno`, และ C++98 stdlib (`remove`) — ไม่มี forbidden functions และไม่ตรวจ `errno` หลัง `write()`

---

## 7. การทดสอบ (Testing & Verification)

เทสทั้งหมดอยู่ใน [tests/http/test_upload.cpp](../../tests/http/test_upload.cpp) (ใช้ `Config::load` จริง, แยก temp directory ใต้ `/tmp`, และลบคืนอัตโนมัติ):

| กลุ่มเทส | จำนวนเช็ก | สิ่งที่พิสูจน์ |
| :--- | :---: | :--- |
| `upload_config_and_limits` | 11 | `upload_enable off` (`403`), `upload_store` ว่าง (`403`) / ไม่มีอยู่ (`404`) / read-only (`403`), `client_max_body_size` พอดี (`201`) / เกิน 1 byte (`413`) ทั้ง upload และ `POST` CGI |
| `raw_binary_upload` | 13 | ไฟล์ binary `40 KB+` ที่มี `\0` + `\r\n--boundary`, `GET` กลับมาตรงทุก byte, อัปโหลดซ้ำชน (`409`) ไม่ทับของเดิม, `/uploads/` & nested path (`403`), `application/json` (`415`), `Content-Type` ว่าง (`400`), upload ที่ `location /` |
| `multipart_upload_rollback` | 13 | Binary + text field + `filename=""` + trailing `;` + `Content-Transfer-Encoding: binary`, `Location` percent-encoded, overlapping boundary `--a--a--a` + `nosniff` + 0-byte file, multi-file rollback ตอน `409`, traversal filenames 6 แบบ (`403`), `base64` (`415`), text-only (`400`) |
| `delete_handler_and_security` | 32 | `DELETE` → `204`, `GET`/`POST`/`DELETE` ผ่าน `upload_store` (`eval_store`), `client_max_body_size 0` override `1M`, dotfile upload blocked (`403`), `PUT` create (`201`) / overwrite (`200`) / dotfile & trailing-slash blocked (`403`), directory 7 แบบ (`403`), symlink/FIFO/read-only/traversal (`403`), disallowed (`405` + `Allow`) |
| `no_fd_leaks` | 1 | วน `POST` + `DELETE` 60 รอบ + missing `DELETE` 100 รอบ (220 operations) แล้วจำนวน open fd ใน `/proc/self/fd` ต้องเท่าเดิม |

```sh
make test-upload                   # คอมไพล์และรันผ่าน Valgrind (70 OK, 0 KO)
make test-upload DETAILS=1         # ดูรายละเอียด expected / actual ทุกเช็ก
```

---

## 8. คำถามยอดฮิตวัน Evaluation (Q&A)

1. **ทำไมไฟล์รูปภาพหรือไฟล์ binary ที่อัปโหลดผ่าน multipart ถึงไม่เสีย?**
   - เพราะ `MultipartParser` เก็บแค่ `(offset, length)` ชี้ไปที่ `body` เดิมโดยไม่ใช้ C-string (`strlen`/`strstr`) ที่หยุดตรง `\0` และ `writeAll()` เขียน raw bytes ผ่าน `write(fd, body.data() + offset, ...)` โดยตรง
2. **ถ้าลูกค้าอัปโหลด 2 ไฟล์ใน multipart เดียวกัน แล้วไฟล์ที่ 2 ชนชื่อซ้ำ (`409`) จะเกิดอะไรขึ้น?**
   - `UploadTransaction` ยังมี `committed == false` ดังนั้นตอน `return failure(409)` destructor จะเรียก `std::remove()` ลบไฟล์ที่ 1 ที่เพิ่งสร้างกลับคืนทันที ไม่ทิ้งข้อมูลครึ่งๆ กลางๆ บนดิสก์
3. **ทำไมสร้างไฟล์อัปโหลดต้องใช้ `O_CREAT | O_EXCL | O_NOFOLLOW`?**
   - `O_EXCL` ป้องกันการเขียนทับไฟล์เดิมและกัน TOCTOU race; `O_NOFOLLOW` กันไม่ให้สร้าง/เขียนตาม symlink ออกไปนอก `upload_store`
4. **ป้องกันการลบ directory หรือลบไฟล์นอก root ใน `DELETE` ยังไง?**
   - URL traversal (`../`, `%2e%2e`) ถูกบล็อกตั้งแต่ `PathResolver::normalizeTarget()` (`403`); โฟลเดอร์แม่ถูก pin ด้วย `openBeneath()`; เป้าหมายเปิดด้วย `openChild()` (`O_NOFOLLOW` บล็อก symlink) และต้องผ่าน `S_ISREG(info.st_mode)` เท่านั้น (directory และ FIFO ได้ `403`)
5. **ความสอดคล้องระหว่าง `GET`, `POST`, `PUT`, `DELETE` เมื่อใช้ `upload_store` และ `client_max_body_size 0`:**
   - ทั้ง `Router` และ `FileMethodHandler` resolve `upload_store` เป็นฐานเดียวกันเมื่อ `upload_enable on` ทำให้ไฟล์ที่อัปโหลดด้วย `POST` สามารถดึงกลับด้วย `GET`/`HEAD`, แก้ไขด้วย `PUT`, และลบด้วย `DELETE` ที่ URL เดียวกันได้ทันที
   - `FileMethodHandler::handle()` ใช้ `LocationConfig::hasClientMaxBodySize()` ทำให้ `client_max_body_size 0;` ใน `location` override เพดานของ `server` เป็น unlimited ได้ถูกต้อง (แก้ไขครบแล้วใน PR `#47`)
