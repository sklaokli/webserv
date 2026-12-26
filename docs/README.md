# Webserv Documentation

โฟลเดอร์ `docs/` เป็นศูนย์รวมเอกสารภายในของทีมสำหรับอธิบายสถาปัตยกรรม, การทำงานภายใน, การตัดสินใจด้าน Security/C++98, โครงสร้างชุดทดสอบ, และเตรียมตัวสำหรับ Peer-Evaluation ของ 42 *(แยกออกจาก root `README.md` เพื่อให้สามารถตัด `docs/` ออกได้ทันทีตอนส่ง Vogsphere)*

---

## โครงสร้างเอกสาร (Documentation Structure)

```text
docs/
├── README.md                              # ภาพรวมระบบและสารบัญเอกสาร (ไฟล์นี้)
├── testing.md                             # โครงสร้าง tests/, TestHarness, fixtures, และ Valgrind
└── modules/
    ├── config-parser.md                   # Module #2 — NGINX Configuration Parser & Utils
    ├── cgi-handler.md                     # Module #7 — CGI Subprocess Engine & CgiSession
    ├── router-static-autoindex.md         # Module #8 — URL Router, Static Files & AutoIndex
    └── file-uploads-delete.md             # Module #9 — File Uploads, PUT & DELETE Handler
```

---

## ภาพรวมสถาปัตยกรรมระบบ (System Architecture)

```mermaid
flowchart LR
    CONF["Configuration File (.conf)"] --> CP["Config & ConfigParser (#2)"]
    CP --> SRV["Server & Epoll Poller (#6)"]
    CLIENT["Browser / curl / 42 Tester"] <-->|"Non-blocking TCP Socket"| SRV
    SRV --> REQ["HTTP/1.1 Request Parser (#5)"]
    REQ --> FMH["FileMethodHandler (#9)"]
    FMH --> RTR["URL Router / Static / AutoIndex (#8)"]
    RTR -->|"RESPONSE (200/301/4xx/5xx)"| RESP["HttpResponse::serialize()"]
    RTR -->|"METHOD_HANDLER (POST/PUT/DELETE)"| FMH
    FMH -->|"201 Created / 200 / 204 / 4xx"| RESP
    RTR -->|"CGI_HANDLER (.py/.sh/.bla)"| CGI["CgiSession & CgiHandler (#7)"]
    CGI -->|"Non-blocking Pipes via Server epoll"| RESP
    RESP --> SRV
```

---

## สารบัญโมดูล (Module Index)

| Issue | โมดูล (Module) | ผู้รับผิดชอบ | ซอร์สโค้ดหลัก | เอกสาร (Documentation) | สถานะเอกสาร |
| :---: | :--- | :---: | :--- | :--- | :---: |
| **#2** | **NGINX Configuration Parser & Utils** | `sklaokli` | `include/config/`, `src/config/`, `src/utils/` | [modules/config-parser.md](./modules/config-parser.md) | Ready |
| **#5** | HTTP/1.1 Request Parser & Response Builder | `pibasri` (`Kawaiiow`) | `include/http/`, `src/http/` | *(เพิ่มใน `modules/http-request-parser.md`)* | Pending |
| **#6** | I/O Multiplexer (`epoll`) & Socket Networking | `pibasri` (`Kawaiiow`) | `include/server/`, `src/server/` | *(เพิ่มใน `modules/server-poller.md`)* | Pending |
| **#7** | **CGI Subprocess Engine (RFC 3875)** | `sklaokli` | `include/cgi/`, `src/cgi/` | [modules/cgi-handler.md](./modules/cgi-handler.md) | Ready |
| **#8** | **URL Router, Static Files & AutoIndex** | `pkhienko` | `include/http/`, `src/http/` | [modules/router-static-autoindex.md](./modules/router-static-autoindex.md) | Ready |
| **#9** | **File Uploads, PUT & DELETE Handler** | `pkhienko` | `include/http/`, `src/http/` | [modules/file-uploads-delete.md](./modules/file-uploads-delete.md) | Ready |
| **#10** | Bonus — Cookies & Session Management | Team | *(TBD)* | *(เพิ่มใน `modules/sessions-cookies.md`)* | Pending |

### เอกสารประกอบอื่นๆ (Guides)

- [testing.md](./testing.md) — คู่มือชุดทดสอบ (`tests/tests.mk`, `tests/run_tests.sh`, `TestHarness`, `fixtures/`, `DETAILS=1`, Valgrind)

---

## แนวทางสำหรับสมาชิกทีมที่จะเพิ่มเอกสารใน `docs/modules/`

เพื่อให้เอกสารทุกโมดูลอ่านเข้าใจง่ายและไปในทิศทางเดียวกัน แนะนำให้ตั้งชื่อไฟล์เป็น kebab-case ไว้ใน `docs/modules/` (เช่น `server-poller.md`, `http-request-parser.md`) และมีหัวข้อหลักดังนี้:

1. **Overview & Responsibilities** — ขอบเขตหน้าที่, Input/Output, และสิ่งที่โมดูลไม่ได้ทำ
2. **Architecture & Diagrams** — แผนผังการทำงานด้วย `mermaid` (`flowchart`, `sequenceDiagram`, `classDiagram`)
3. **File & Function Breakdown** — ไล่โครงสร้างไฟล์, class/struct, และฟังก์ชันสำคัญพร้อมลิงก์อ้างอิง (`../../src/...`)
4. **Edge Cases & Security / 42 Subject Compliance** — ข้อจำกัด C++98, allowed external functions, การป้องกัน leak/crash
5. **Testing & Verification** — วิธีรัน test suite และสรุปรายการที่ทดสอบ
6. **Evaluation Q&A** — คำถามที่มักถูกถามในวัน Peer-Evaluation และแนวคำตอบ
