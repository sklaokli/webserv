# Webserv Module Documentation

โฟลเดอร์ `Documents/` เป็นศูนย์รวมเอกสารอธิบายสถาปัตยกรรม, การทำงานภายใน, การตัดสินใจด้าน Security/C++98, และแนวทางการทดสอบของแต่ละโมดูลในโปรเจกต์ `webserv` เพื่อให้สมาชิกในทีมทุกคนใช้อ้างอิงร่วมกันและเตรียมตัวสำหรับ Peer-Evaluation ของ 42

---

## ภาพรวมสถาปัตยกรรมระบบ (System Architecture)

```mermaid
flowchart LR
    CONF["Configuration File (.conf)"] --> CP["Config & ConfigParser"]
    CP --> SRV["Server & Epoll Poller (#6)"]
    CLIENT["Browser / curl / 42 Tester"] <-->|"Non-blocking TCP Socket"| SRV
    SRV --> REQ["HTTP/1.1 Request Parser (#5)"]
    REQ --> FMH["FileMethodHandler (#9)"]
    FMH --> RTR["URL Router / Static / AutoIndex (#8)"]
    RTR -->|"RESPONSE (200/301/4xx/5xx)"| RESP["HttpResponse::serialize()"]
    RTR -->|"METHOD_HANDLER (POST/DELETE)"| FMH
    FMH -->|"201 Created / 204 No Content / 4xx"| RESP
    RTR -->|"CGI_HANDLER (.py/.sh/.bla)"| CGI["CGI Subprocess Engine (#7)"]
    CGI -->|"Non-blocking Pipes via epoll"| RESP
    RESP --> SRV
```

---

## สารบัญโมดูล (Module Index)

| Issue | โมดูล (Module) | ผู้รับผิดชอบ | ซอร์สโค้ดหลัก | เอกสาร (Documentation) | สถานะเอกสาร |
| :---: | :--- | :---: | :--- | :--- | :---: |
| **#2** | NGINX Configuration Parser | `sklaokli` | `include/config/`, `src/config/` | *(เพิ่มไฟล์เช่น `config-parser.md`)* | Pending |
| **#5** | HTTP/1.1 Request Parser & Response Builder | `pibasri` (`Kawaiiow`) | `include/http/`, `src/http/` | *(เพิ่มไฟล์เช่น `http-request-parser.md`)* | Pending |
| **#6** | I/O Multiplexer (`epoll`) & Socket Networking | `pibasri` (`Kawaiiow`) | `include/server/`, `src/server/` | *(เพิ่มไฟล์เช่น `server-poller.md`)* | Pending |
| **#7** | CGI Subprocess Engine (RFC 3875) | `sklaokli` | `include/cgi/`, `src/cgi/` | *(เพิ่มไฟล์เช่น `cgi-handler.md`)* | Pending |
| **#8** | **URL Router, Static Files & AutoIndex** | `pkhienko` | `include/http/`, `src/http/` | [router-static-autoindex.md](./router-static-autoindex.md) | Ready |
| **#9** | **File Uploads & DELETE Method Handler** | `pkhienko` | `include/http/`, `src/http/` | [file-uploads-delete.md](./file-uploads-delete.md) | Ready |
| **#10** | Bonus — Cookies & Session Management | Team | *(TBD)* | *(เพิ่มไฟล์เช่น `sessions-cookies.md`)* | Pending |

---

## แนวทางสำหรับสมาชิกทีมที่จะเพิ่มเอกสารใน `Documents/`

เพื่อให้เอกสารทุกโมดูลอ่านเข้าใจง่ายและไปในทิศทางเดียวกัน แนะนำให้ตั้งชื่อไฟล์เป็น kebab-case (เช่น `config-parser.md`, `server-poller.md`, `cgi-handler.md`) และมีหัวข้อหลักดังนี้:

1. **Overview & Responsibilities** — ขอบเขตหน้าที่, Input/Output, และสิ่งที่โมดูลไม่ได้ทำ
2. **Architecture & Diagrams** — แผนผังการทำงานด้วย `mermaid` (`flowchart`, `sequenceDiagram`, `classDiagram`)
3. **File & Function Breakdown** — ไล่โครงสร้างไฟล์, class/struct, และฟังก์ชันสำคัญพร้อมเลขบรรทัด
4. **Edge Cases & Security / 42 Subject Compliance** — ข้อจำกัด C++98, allowed external functions, การป้องกัน leak/crash
5. **Testing & Verification** — วิธีรัน test suite และสรุปรายการที่ทดสอบ
6. **Evaluation Q&A** — คำถามที่มักถูกถามในวัน Peer-Evaluation และแนวคำตอบ
