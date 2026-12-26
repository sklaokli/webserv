# Module #2 — NGINX Configuration Parser & Base Utilities

- **GitHub Issue:** `#2` (`NGINX Configuration Parser`, sub-issues `#18`–`#21`, refined in PR `#47`)
- **Owner:** `sklaokli`
- **Test Suite:** [tests/config/test_config.sh](../../tests/config/test_config.sh) (`119` checks, ผ่าน Valgrind 0 leaks)

---

## 1. ภาพรวมและขอบเขตหน้าที่ (Overview & Scope)

โมดูล `#2` รับผิดชอบชั้น **Configuration Parsing, Validation, Inheritance และ Base Utilities (`Utils`, `Logger`)** โดยอ่านไฟล์คอนฟิกสไตล์ NGINX (เช่น `conf/default.conf`, `conf/eval.conf`) แปลงเป็นโครงสร้าง `Config` → `ServerConfig` → `LocationConfig` ที่ผ่านการตรวจสอบและ resolve ค่าเริ่มต้น/การสืบทอดทั้งหมดตั้งแต่ตอน start server (fail-fast ก่อนเปิด socket)

### สิ่งที่โมดูลนี้ทำ และไม่ได้ทำ

| อยู่ในความรับผิดชอบของ `#2` | อยู่นอกขอบเขตของ `#2` (จัดการโดยโมดูลอื่น) |
| :--- | :--- |
| Lexing & Tokenizing (`{`, `}`, `;`, `#` comment, single/double quotes, escape) พร้อมระบุตำแหน่ง `line:column` | การเปิด listening socket และ `bind()` จริง (`#6`) |
| ตรวจ syntax และ semantic ของทุก directive ใน `server` และ `location` | การจับคู่ `Host` header ตอนรับ HTTP request (`#5`) |
| Resolve การสืบทอด `root`, `index`, `client_max_body_size` และกำหนด default server ต่อ `host:port` | การตรวจสอบไฟล์จริงบนดิสก์ (`root`, `upload_store`, `cgi_ext` binary) (`#7`, `#8`, `#9`) |
| กัน conflict ข้าม server block (ชื่อซ้ำแบบ case-insensitive, unnamed ซ้ำ, `0.0.0.0:port` ชน specific IP) | การ reload config ขณะ server กำลังรัน (นอกขอบเขต subject) |
| CLI flags (`-d`/`--debug`, `-t`/`--test`), `Logger` และ `Utils` namespace | Runtime HTTP request/response handling (`#5`, `#8`, `#9`) |

---

## 2. โครงสร้างไฟล์และความสัมพันธ์ระหว่างคลาส (Architecture)

| ไฟล์ Header | ไฟล์ Source | หน้าที่หลัก |
| :--- | :--- | :--- |
| [include/config/Config.hpp](../../include/config/Config.hpp) | [src/config/Config.cpp](../../src/config/Config.cpp) | Entry point `Config::load(path)`, เก็บ `std::vector<ServerConfig>`, mark default server ต่อ endpoint, และ `dump()` สำหรับโหมด `--debug` |
| [include/config/ConfigParser.hpp](../../include/config/ConfigParser.hpp) | [src/config/ConfigParser.cpp](../../src/config/ConfigParser.cpp) | Tokenizer → Recursive Block Parser → Semantic Validator & Inheritance Resolver |
| [include/config/ServerConfig.hpp](../../include/config/ServerConfig.hpp) | [src/config/ServerConfig.cpp](../../src/config/ServerConfig.cpp) | เก็บคอนฟิกของแต่ละ `server { ... }` พร้อม `getEndpoint()` และ `findLocation(uri)` (longest segment-boundary prefix match) |
| [include/config/LocationConfig.hpp](../../include/config/LocationConfig.hpp) | [src/config/LocationConfig.cpp](../../src/config/LocationConfig.cpp) | เก็บคอนฟิกของแต่ละ `location <path> { ... }`, `hasClientMaxBodySize()`, `isMethodAllowed()`, `hasRedirect()`, `hasCgi()` |
| [include/utils/Utils.hpp](../../include/utils/Utils.hpp) | [src/utils/Utils.cpp](../../src/utils/Utils.cpp) | `namespace Utils`: `readFile()`, `toString()`, `toInt()`, `normalizePath()`, `join()` |
| [include/utils/Logger.hpp](../../include/utils/Logger.hpp) | [src/utils/Logger.cpp](../../src/utils/Logger.cpp) | `namespace Logger`: `DEBUG`/`INFO`/`WARN`/`ERROR`, timestamp guard สำหรับ `std::localtime()` |

### Pipeline การโหลด Configuration

```mermaid
flowchart LR
    FILE[".conf File"] --> READ["Utils::readFile()"]
    READ --> TOK["ConfigParser::tokenize()\n(line:column, quotes, comments)"]
    TOK --> AST["ConfigParser::parseBlocks()\n(server -> location AST)"]
    AST --> BUILD["ConfigParser::buildServers()\n(validate, normalize, inherit)"]
    BUILD --> DEF["Config::load()\n(mark default server per host:port)"]
    DEF --> USE["const Config\n(immutable for Server & Router)"]
```

### ความสัมพันธ์ของข้อมูล (Class Diagram)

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

## 3. รายละเอียดการทำงานสำคัญ (Key Implementation Details)

### 3.1 Lexer & Quoted Values (`ConfigParser::tokenize`)
- รองรับ `#` comment จนจบบรรทัด และตรวจ null byte (`\0`) แม้ภายใน comment หรือ quoted string
- รองรับ `'...'` และ `"..."` พร้อม escape `\\` และ matching quote (เช่น `root './site #1';`, `index ';';`)
- ไม่อนุญาตให้มี quote แทรกกลางคำที่ไม่ได้เปิด quote และต้องมี boundary (`whitespace`, `#`, `{`, `}`, `;`) หลังปิด quote เสมอ
- เก็บ `line` และ `column` ในทุก `Token` เพื่อรายงาน `Configuration error at line:col: ...` ได้แม่นยำ

### 3.2 Semantic Validation & Normalization (`ConfigParser::buildServers` / `buildServer` / `buildLocation`)
- **Host & Port (`applyListen`, `normalizeHost`):**
  - แปลง `localhost` → `127.0.0.1` และ validate IPv4 ทั้ง 4 octets (`0`–`255`)
  - พอร์ตต้องอยู่ในช่วง `1`–`65535`; หากตั้งทั้ง `host` และ `listen <host>:<port>` ต้องตรงกัน
  - ป้องกัน **wildcard bind overlap**: ห้ามประกาศ `0.0.0.0:<port>` ร่วมกับ specific IP เช่น `127.0.0.1:<port>` บนพอร์ตเดียวกัน (กัน `EADDRINUSE` ตอน `bind()`)
- **Virtual Host Uniqueness (`applyServerName`, `buildServers`):**
  - แปลง `server_name` เป็นตัวพิมพ์เล็ก (lowercase) ตั้งแต่ตอน parse เพื่อให้ตรงกับ RFC 9110 §7.2 (case-insensitive `Host`)
  - ห้าม `server_name` ซ้ำทั้งภายใน block เดียวกันและข้าม `server` block บน `host:port` เดียวกัน
  - อนุญาตให้มี unnamed `server` ได้เพียง 1 block ต่อ `host:port`
- **Location Rules & Inheritance (`buildLocation`):**
  - `<path>` ต้องขึ้นต้นด้วย `/`, ห้ามมี segment `.` หรือ `..`, และ normalize ก่อนเช็กซ้ำ (เช่น `/uploads` กับ `/uploads/` ถือว่าซ้ำ)
  - `root` และ `alias` ใช้ร่วมกันไม่ได้ (mutually exclusive) และถ้าใช้ `alias` จะไม่สืบทอด `server.root`
  - `index` ห้ามว่าง, ห้ามเป็น `.` / `..`, และห้ามมี `/` หรือ `\`
  - `client_max_body_size` รองรับ suffix `K`/`M`/`G` พร้อมกัน integer overflow ด้วย `std::numeric_limits<std::size_t>::max()`; ติดธง `_hasClientMaxBodySize` เพื่อแยก `client_max_body_size 0;` (unlimited ที่ location กำหนดเอง) ออกจากค่าที่ไม่ได้ตั้ง
  - ห้ามซ้ำใน `error_page` status code, `allow_methods`, `cgi_ext`, และ directive แบบ non-repeatable ทั้งหมด
  - ถ้า `upload_enable on` ต้องมี `upload_store` ที่ไม่ว่าง

### 3.3 Longest Prefix Matching (`ServerConfig::findLocation`)
- Normalize URI และเทียบกับทุก `LocationConfig` บนขอบเขต segment (`normUri == normLoc`, `normLoc == "/"`, หรือ `normUri[normLoc.length()] == '/'`)
- ใช้ `normLoc.length() > longestMatchLen` เพื่อเลือก location ที่เฉพาะเจาะจงที่สุดโดยไม่ชน prefix ปลอม (เช่น `/alias2` ไม่จับคู่ `/alias`)

---

## 4. Edge Cases & 42 Subject Compliance

- **C++98 Strict:** คอมไพล์ผ่าน `-Wall -Wextra -Werror -std=c++98 -pedantic` ใช้ `std::size_t` (`<cstddef>`) และไม่มี C++11 features
- **Allowed Functions:** ใช้เฉพาะ C++98 standard library (`<fstream>`, `<sstream>`, `<ctime>`, `<cstring>`, `<limits>`) ไม่มีฟังก์ชัน OS นอกรายการ
- **Null-Safety ใน `Logger::log()`:** เช็ก `std::localtime(&now)` ว่าไม่เป็น `NULL` และเช็กค่าคืนของ `std::strftime()` ก่อนพิมพ์ (fallback เป็น `0000-00-00 00:00:00`)
- **Zero Memory Leaks:** ทดสอบทั้ง valid และ invalid config ภายใต้ Valgrind (ผ่าน 0 leaks แม้ตอน throw exception ระหว่าง parse)

---

## 5. การทดสอบ (Testing & Verification)

เทสทั้งหมดอยู่ใน [tests/config/test_config.sh](../../tests/config/test_config.sh) พร้อม fixture ใน [tests/config/fixtures/](../../tests/config/fixtures/) (`valid/` 4 ไฟล์ + `invalid/` 48 ไฟล์ + `conf/default.conf` และ `conf/eval.conf`):

- **Valid configs:** ทดสอบ CLI `-t --debug`, ค่าที่ inherit (`location_inheritance.conf`), shared endpoint / default server, distinct ports, และ memcheck ด้วย Valgrind
- **Invalid configs (48 cases):** ทดสอบทั้ง exit status `1` และข้อความ error diagnostic ที่ตรงกันทุกเคส (syntax, null bytes, quotes, overflow, duplicate names/codes/methods, wildcard conflict, `index` มี `/`, `location` มี `..`)

```sh
make test-config              # รัน config suite ทั้งหมดผ่าน Valgrind (119 OK, 0 KO)
make test-config DETAILS=1    # ดู input และ expected/actual ของทุก fixture
./webserv -t -d conf/default.conf   # ทดสอบ parse และ dump config โดยไม่เปิด server
```

---

## 6. คำถามยอดฮิตวัน Evaluation (Q&A)

1. **ทำไมต้องเช็ก `0.0.0.0:8080` กับ `127.0.0.1:8080` ตั้งแต่ตอน parse?**
   - เพราะบน Linux เมื่อ socket หนึ่ง `bind()` บน `0.0.0.0:8080` แล้ว การ `bind()` อีกตัวบน `127.0.0.1:8080` จะล้มเหลวด้วย `EADDRINUSE` การดักตั้งแต่ `ConfigParser` ทำให้แจ้ง `line:column` ชัดเจนและ fail-fast
2. **ทำไม `LocationConfig` ต้องมี `_hasClientMaxBodySize` แยกจาก `_clientMaxBodySize == 0`?**
   - เพราะ `0` แปลว่า "ไม่จำกัดขนาด" (ตาม NGINX) หาก `server` ตั้ง `1M` แล้ว `location` ตั้ง `0` ถ้าใช้เงื่อนไข `size > 0` จะเผลอ fallback ไปใช้ `1M` ของ `server`
3. **ทำไมต้อง lowercase `server_name` ตั้งแต่ตอน parse?**
   - ตาม RFC 9110 ชื่อโดเมนใน `Host` เป็น case-insensitive (`Example.COM` กับ `example.com` คือ host เดียวกัน) การ lowercase ตั้งแต่ตอน parse ทำให้ทั้งการตรวจ duplicate ใน config และการแมตช์ `Host` ตอนรับ request ทำงานตรงกันเสมอ
