# Testing Architecture & Guide

เอกสารนี้อธิบายโครงสร้างชุดทดสอบ (`tests/`), การแยก `tests/tests.mk`, การใช้ `TestHarness` ร่วมกัน, และแนวทางการเพิ่ม test suite ใหม่ในโปรเจกต์ `webserv`

---

## 1. โครงสร้างโฟลเดอร์ `tests/`

ทุกโมดูลใช้รูปแบบเดียวกันคือไฟล์รันเทส `test_*.{cpp,sh,py}` คู่กับโฟลเดอร์ `fixtures/` ของตัวเอง:

```text
tests/
├── tests.mk                 # Target สำหรับ test-* (ถูก -include จาก root Makefile)
├── run_tests.sh             # Single source of truth สำหรับคำสั่งรันและสรุปผลทุก suite
├── common/
│   ├── TestHarness.hpp      # C++98 shared test harness (assertions, compact/details, fs helpers)
│   └── TestHarness.cpp
├── config/
│   ├── test_config.sh       # CLI integration tests (119 checks)
│   └── fixtures/            # valid/ (4), invalid/ (48)
├── http/
│   ├── test_router.cpp      # Router, static files, AutoIndex, HttpResponse (81 checks)
│   ├── test_upload.cpp      # POST/PUT/DELETE, MultipartParser, limits (70 checks)
│   └── fixtures/            # router.conf.in, upload.conf.in, router/, upload/, requests/, www/
├── cgi/
│   ├── test_cgi.cpp         # CgiHandler standalone + Server/epoll CgiSession (43 checks)
│   └── fixtures/            # server.conf.in, hello.py, echo.py, infinite.py, hello.sh, ...
└── server/
    ├── test_poller.cpp      # Poller epoll wrapper unit tests (17 checks)
    ├── test_connection.cpp  # ListenSocket & Connection unit tests (37 checks)
    ├── test_server.py       # Live-server E2E + Valgrind + SIGINT/SIGTERM (11 checks)
    └── fixtures/            # connection.conf.in, server.conf.in, www/index.html
```

---

## 2. วิธีรันเทส (Commands)

| คำสั่ง | สิ่งที่รัน |
| :--- | :--- |
| `make test` | รันครบทั้ง 7 suites (รวม Valgrind ทุก suite + live-server `valgrind_clean_shutdown`) และพิมพ์ `[webserv summary]` |
| `make test DETAILS=1` | รันครบทั้ง 7 suites พร้อมรายละเอียด `expected` / `actual` ของทุกเช็ก |
| `make test-config` | รันเฉพาะ config suite (`119` checks) |
| `make test-http` | รัน `test-router` (`81`) + `test-upload` (`70`) |
| `make test-cgi` | รันเฉพาะ CGI suite (`43` checks) |
| `make test-server` | รัน `test-poller` (`17`) + `test-connection` (`37`) + `test-server-e2e` (`10`) |
| `make test-valgrind` | รัน `test_server.py --valgrind` (`11` checks รวม `--track-fds=yes`) |
| `python3 tests/server/test_server.py --timeout ./webserv` | รันรวมเทส inactivity timeout 60 วินาที (ไม่รวมใน `make test` ปกติเพื่อความเร็ว) |

*(ทุกคำสั่ง `make test-*` รองรับ `DETAILS=1` เช่น `make test-router DETAILS=1` และ `DEBUG=1` เช่น `make -j re DEBUG=1 && make test DEBUG=1`)*

---

## 3. รูปแบบผลลัพธ์มาตรฐาน (Unified Output Format)

ทุก suite (`sh`, `C++`, `Python`) พิมพ์ผลในรูปแบบเดียวกัน:

- **Compact mode (ค่าเริ่มต้น):** `<case_name>  <passed>/<total>  [OK|KO]` (ความกว้างคงที่ ไม่ห่อบรรทัด หากมีเช็กที่พังจะพิมพ์ `[KO] label (expected: ..., actual: ...)` ใต้เคสนั้นทันที)
- **Details mode (`DETAILS=1`):** พิมพ์ทุกเช็กพร้อม `expected:` และ `actual:`
- **Summary report (`make test`):**

```text
[webserv summary]

config       119 OK,  0 KO  [OK]
router        81 OK,  0 KO  [OK]
upload        70 OK,  0 KO  [OK]
cgi           43 OK,  0 KO  [OK]
poller        17 OK,  0 KO  [OK]
connection    37 OK,  0 KO  [OK]
server        11 OK,  0 KO  [OK]

Total: 378 OK, 0 KO (7/7 suites passed)
```

---

## 4. หลักการออกแบบ Fixtures และ Valgrind

1. **ไม่แก้ไฟล์ที่ Git ติดตาม:** `test_router.cpp` และ `test_upload.cpp` ใช้ `TestHarness::copyTree()` คัดลอก static fixtures จาก `tests/http/fixtures/` ไปยัง `/tmp/webserv_*_<pid>` แล้วลบคืนอัตโนมัติใน destructor
2. **Dynamic Config Templates (`.conf.in`):** ใช้ `TestHarness::renderTemplate()` แทนที่ placeholder เช่น `{{ROOT}}`, `{{PORT}}` เพื่อให้ใช้พอร์ตว่างแบบสุ่มและ path ชั่วคราวโดยไม่ชนกัน
3. **OS-only Artifacts สร้างตอนรัน:** `symlink`, `mkfifo`, `chmod 000`/`0500`/`0600` สร้างใน `/tmp` เท่านั้นเพราะ Git ไม่สามารถเก็บ FIFO หรือ permission พิเศษเหล่านี้ได้
4. **Valgrind Exit Code `42`:** `run_tests.sh` รันทุก suite ภายใต้ `valgrind --error-exitcode=42` และจับเคสที่เทสผ่านแต่มี leak แสดงเป็น `[KO] (valgrind)` พร้อมคืน exit code `1` ให้ CI ทันที
5. **แยก Build กับ Tests ชัดเจน:** Root `Makefile` ใช้ `-include tests/tests.mk` ทำให้สามารถตัดโฟลเดอร์ `tests/` และ `docs/` ออกตอนส่ง Vogsphere ได้โดยไม่กระทบการคอมไพล์ `./webserv`

---

## 5. วิธีเพิ่ม Test Suite ใหม่ (เช่น `test_request.cpp` สำหรับ #5)

1. สร้างไฟล์เทส `tests/http/test_request.cpp` โดย include `"common/TestHarness.hpp"` และเก็บ fixture ไว้ใน `tests/http/fixtures/`
2. เพิ่มไฟล์ใน `TEST_FMT_FILES`, เพิ่ม build target `$(OBJ_DIR)/test_request`, และเพิ่ม phony target `test-request` ใน [tests/tests.mk](../tests/tests.mk)
3. เพิ่ม case `request)` ใน `exec_suite()` และเพิ่ม `request` ในลูป `for name in ...` ของ [tests/run_tests.sh](../tests/run_tests.sh)
4. รัน `make format && make test DEBUG=1` เพื่อยืนยัน formatting และ Valgrind 0 leaks
