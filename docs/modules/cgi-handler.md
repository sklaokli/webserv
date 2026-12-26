# Module #7 — CGI Subprocess Engine (RFC 3875)

- **GitHub Issue:** `#7` (`CGI Subprocess Engine`, sub-issues `#26`–`#30`, merged via PR `#36` & `#49`, debug logs added in PR `#52`)
- **Owner:** `sklaokli`
- **Depends On:** Module `#6` (`Server`, `Poller`, `IEventHandler`), Module `#8` (`PathResolver`, `Router`, `HttpResponse`)
- **Test Suite:** [tests/cgi/test_cgi.cpp](../../tests/cgi/test_cgi.cpp) (`43` checks, ผ่าน Valgrind 0 leaks)

---

## 1. ภาพรวมและขอบเขตหน้าที่ (Overview & Scope)

โมดูล `#7` รับผิดชอบการรันสคริปต์ CGI (เช่น `.py`, `.sh`, `.php`) แบบ **non-blocking 100%** ภายใน **single `epoll` event loop** เดียวกับ client sockets ของ `Server` โดยไม่ทำให้เซิร์ฟเวอร์ค้าง ไม่เกิด pipe deadlock กับ body ขนาดใหญ่ (>1 MB) และไม่ทิ้ง zombie process หรือ fd leak

### สิ่งที่โมดูลนี้ทำ และไม่ได้ทำ

| อยู่ในความรับผิดชอบของ `#7` | อยู่นอกขอบเขตของ `#7` (จัดการโดยโมดูลอื่น) |
| :--- | :--- |
| ตรวจสอบความปลอดภัยของสคริปต์ก่อน `fork()` (`validateScript` ผ่าน `PathResolver::openBeneath`) | การตัดสินใจ route ว่า URL ไหนเข้า `CGI_HANDLER` และการแยก `PATH_INFO` (`#8`) |
| สร้าง bidirectional pipes (`inPipe`, `outPipe`), ตั้ง `O_NONBLOCK` + `FD_CLOEXEC`, `fork()`, `dup2()`, `chdir()`, `execve()` | การ de-chunk `Transfer-Encoding: chunked` และบังคับ `client_max_body_size` (`#5`, `#9`) |
| สร้างตัวแปรแวดล้อมตาม RFC 3875 (`REQUEST_METHOD`, `QUERY_STRING`, `SCRIPT_FILENAME`, `PATH_INFO`, `CONTENT_LENGTH`, `HTTP_*`) | การส่ง HTTP response bytes กลับ client socket (`#5`, `#6`) |
| ลงทะเบียน stdin/stdout pipe fds เข้า `Server`/`Poller` ผ่าน `CgiSession` + `PipeHandler : IEventHandler` | การสร้าง `CgiHandler::Request` จาก parsed HTTP request ใน `Connection` (`#5`) |
| บังคับ timeout 5 วินาที (`SIGKILL` + `waitpid` → `504 Gateway Timeout`), `cancel()` เมื่อ client หลุด, และ zombie reaper ใน `Server` | Cookies / Session storage (`#10`) |
| Parse CGI headers (`Status:`, custom headers, multi-value `Set-Cookie`) → `HttpResponse` (`502 Bad Gateway` เมื่อ output ผิดรูป) | — |

---

## 2. โครงสร้างไฟล์และความสัมพันธ์ระหว่างคลาส (Architecture)

| ไฟล์ Header | ไฟล์ Source | หน้าที่หลัก |
| :--- | :--- | :--- |
| [include/cgi/CgiHandler.hpp](../../include/cgi/CgiHandler.hpp) | [src/cgi/CgiHandler.cpp](../../src/cgi/CgiHandler.cpp) | Core subprocess engine: `start()`, `stepWrite()`/`closeStdin()`, `stepRead()`/`finishRead()`, `reap()`, `terminate()`, `buildResponse()`, `validateScript()`, `toHttpResponse()` |
| [include/cgi/CgiSession.hpp](../../include/cgi/CgiSession.hpp) | [src/cgi/CgiSession.cpp](../../src/cgi/CgiSession.cpp) | `ICgiListener` และ `CgiSession` (พร้อม nested `PipeHandler : IEventHandler`) เชื่อม CGI pipes เข้า `Server`/`Poller` และจัดการ timeout (`504`) / `cancel()` |
| [include/server/Server.hpp](../../include/server/Server.hpp) | [src/server/Server.cpp](../../src/server/Server.cpp) | เพิ่ม `detachHandler(fd)` (ลบจาก `Poller` ก่อน `close()` + deferred delete), `onTimeout()`, `reapZombies()`, และ `pollOnce()` |

### ลำดับการทำงานแบบ Non-blocking ผ่าน Single `epoll` Loop

```mermaid
sequenceDiagram
    participant Caller as Connection / Caller
    participant Sess as CgiSession
    participant Srv as Server / Poller (epoll)
    participant CGI as Child Process (execve)

    Caller->>Sess: validateScript() -> session.start(interpreter, req)
    Sess->>CGI: pipe() x2 + fork() + dup2() + chdir() + execve()
    Sess->>Srv: registerHandler(stdinPipe, EPOLLOUT)
    Sess->>Srv: registerHandler(stdoutPipe, EPOLLIN)

    loop Single epoll_wait loop
        Srv-->>Sess: EPOLLOUT on stdinFd -> stepWrite()
        Note over Sess,Srv: เมื่อส่ง body ครบ: detachHandler(stdinFd) -> closeStdin() (EOF to CGI)
        Srv-->>Sess: EPOLLIN on stdoutFd -> stepRead()
    end

    alt Normal EOF on stdoutFd
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: finishRead() -> close fds + waitpid(WNOHANG)
        Sess->>Caller: onCgiComplete(HttpResponse 200/201/502)
    else Timeout (5s) in Server::checkTimeouts()
        Srv->>Sess: PipeHandler::onTimeout()
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: terminate() -> kill(SIGKILL) + waitpid(0)
        Sess->>Caller: onCgiComplete(HttpResponse 504)
    else Client disconnects mid-CGI
        Caller->>Sess: cancel() (suppresses callback)
        Sess->>Srv: detachHandler(stdinFd & stdoutFd)
        Sess->>CGI: terminate() -> kill(SIGKILL) + waitpid(0)
    end
```

---

## 3. รายละเอียดการทำงานสำคัญ (Key Implementation Details)

### 3.1 การป้องกัน Pipe Deadlock (`O_NONBLOCK` + Concurrent `EPOLLOUT`/`EPOLLIN`)
- ถ้าส่ง body ขนาดใหญ่ (>64 KB เช่น `1.5 MB`) เข้า `inPipe` แบบ blocking โดยไม่อ่าน `outPipe` พร้อมกัน ทั้ง parent และ child จะค้างถาวรเมื่อ pipe buffer เต็ม
- `CgiSession` ลงทะเบียนทั้ง `stdinFd` (`EPOLLOUT`) และ `stdoutFd` (`EPOLLIN`) เข้า `Poller` พร้อมกัน ทำให้ `epoll_wait` สลับเขียนเข้า stdin และอ่านจาก stdout จนจบโดยไม่ deadlock
- เมื่อส่ง body หมด (หรือ `body.empty()` ตั้งแต่เริ่ม) จะปิด write-end ของ `inPipe` ทันทีเพื่อให้ CGI ได้รับ `EOF`

### 3.2 ลำดับ Detach-Before-Close (`Server::detachHandler`)
- หาก `close(fd)` ก่อน `epoll_ctl(EPOLL_CTL_DEL)` จะเกิด warning `EBADF` และเสี่ยงชน fd ที่ถูก reuse
- `CgiHandler` แยก `stepWrite()` / `stepRead()` ออกจากการปิด fd (`closeStdin()` / `finishRead()`) เพื่อให้ `CgiSession` เรียก `_server.detachHandler(fd)` ถอด fd ออกจาก `Poller` และ `Server::_handlers` **ก่อน** `close(fd)` เสมอ และย้าย `PipeHandler*` ไปลบใน `_pendingDelete` หลังจบ `handleEvent()` (ปลอดภัย 100% จาก use-after-free)

### 3.3 จัดการ `EPOLLIN | EPOLLHUP` อย่างถูกต้อง
- บน Linux เมื่อ child เขียนข้อมูลเสร็จแล้วปิด stdout ทันที kernel มักส่ง `EPOLLIN | EPOLLHUP` มาพร้อมกัน
- `PipeHandler::handleEvent()` จึงเช็ก `if (events & EPOLLIN)` ก่อน `else if (events & (EPOLLERR | EPOLLHUP))` เพื่อดูดข้อมูลที่ค้างใน pipe buffer ออกจนหมดก่อนจบ session (ไม่ทำข้อมูลท้าย body หาย)

### 3.4 Script Validation & CGI Output Parsing
- **`CgiHandler::validateScript()`:** ใช้ `PathResolver::openBeneath()` ยืนยันว่าไฟล์สคริปต์มีอยู่จริง (`404`), ไม่ใช่ symlink (`O_NOFOLLOW` → `403`), และเป็น regular file (`S_ISREG` → `403`) ก่อน `fork()`
- **`CgiHandler::buildResponse()` & `toHttpResponse()`:**
  - รองรับตัวคั่น header/body ทั้ง `\r\n\r\n` และ `\n\n`
  - แปลง `Status: <code> <reason>` เป็น HTTP status code (default `200 OK`)
  - เก็บ header ด้วย `HttpResponse::addHeader()` ทำให้รองรับ multi-value header เช่นหลาย `Set-Cookie` ได้ครบถ้วน
  - หาก script crash ก่อนส่ง header หรือ output ผิดรูป คืน `Router::error(502, server)` (ใช้ custom `error_page 502` อัตโนมัติ)
  - หาก script ค้างเกิน timeout คืน `Router::error(504, server)`

### 3.5 Process Lifecycle & Zombie Prevention
- `CgiHandler::start()` เรียก `std::cout.flush()` และ `std::cerr.flush()` ก่อน `fork()` ป้องกัน buffer ซ้ำใน child process
- ใน child process ถ้า `dup2`, `chdir`, หรือ `execve` ล้มเหลว จะ `std::exit(127)` ทันที
- เมื่อ timeout หรือ `cancel()` จะส่ง `kill(_pid, SIGKILL)` แล้ว `waitpid(_pid, &status, 0)` ทันทีเพื่อเก็บกวาด child ไม่ให้ค้างเป็น `<defunct>`
- `Server::reapZombies()` เรียก `while (::waitpid(-1, &status, WNOHANG) > 0) {}` ในทุก tick ของ event loop และตอน `shutdown()` เป็นชั้นป้องกันเสริม

---

## 4. Edge Cases & 42 Subject Compliance

- **Single `epoll` loop:** `CgiSession` ใช้ `Poller::getInstance()` ตัวเดียวกับ `ListenSocket` และ `Connection` ไม่มี `poll`/`epoll` ตัวที่สอง
- **No `errno` after I/O:** `stepWrite()` และ `stepRead()` ตัดสินใจจากค่าคืนของ `write()`/`read()` (`<= 0`) โดยไม่เช็ก `errno`
- **Allowed `fcntl()` flags:** `configureParentFd()` ใช้เฉพาะ `fcntl(fd, F_SETFL, O_NONBLOCK)` และ `fcntl(fd, F_SETFD, FD_CLOEXEC)` (ป้องกัน child CGI สืบทอด pipe/socket fds ของ request อื่น)
- **Allowed External Functions:** ใช้เฉพาะ `pipe`, `fork`, `dup2`, `chdir`, `execve`, `fcntl`, `read`, `write`, `close`, `waitpid`, `kill` (ตรวจด้วย `nm -u webserv` ผ่าน 100%)
- **Callback Re-entrancy Safety:** `CgiSession::finish()` ตั้ง `_completed = true`, detach pipes, และเคลียร์ `_listener` ก่อนเรียก `listener->onCgiComplete(response)` เป็นคำสั่งสุดท้าย จึงปลอดภัยแม้ callback จะ `delete` ตัว `CgiSession` ทันที
- **Debug Logging (`DEBUG=1`):** `CgiSession` รายงาน lifecycle events (`start`, `complete`, `timeout`, `cancel`) ผ่าน `Logger::debug(...)` เมื่อคอมไพล์ด้วย `DEBUG=1` หรือรันด้วย `-d`/`--debug`
- **Hardening Backlog (Issue `#53`):** การจำกัดขนาด `_rawOutput` (`MAX_OUTPUT_SIZE`) และการกัน race ระหว่าง `Server::reapZombies()` กับ `CgiHandler::_pid` ถูกติดตามไว้ใน Issue `#53` เพื่อทำให้จบหลังเชื่อม `#5`

---

## 5. การทดสอบ (Testing & Verification)

เทสทั้งหมดอยู่ใน [tests/cgi/test_cgi.cpp](../../tests/cgi/test_cgi.cpp) พร้อมสคริปต์และ config fixture ใน [tests/cgi/fixtures/](../../tests/cgi/fixtures/):

| กลุ่มเทส | จำนวนเช็ก | สิ่งที่พิสูจน์ |
| :--- | :---: | :--- |
| `get_and_headers` | 8 | `Status: 201 Created`, `QUERY_STRING`, `HTTP_X_TOKEN`, `REMOTE_ADDR`, `SERVER_PORT`, multi `Set-Cookie` (2 headers) |
| `large_body_no_deadlock` | 5 | ส่ง `POST` ขนาด `1.5 MB` เข้า `echo.py` แล้วรับกลับครบทุก byte โดยไม่ deadlock |
| `relative_path_chdir` | 2 | `chdir()` ไปยังโฟลเดอร์ของสคริปต์ก่อน `execve` (อ่านไฟล์ `sibling.txt` ด้วย relative path ได้) |
| `shell_interpreter` | 2 | รองรับหลาย interpreter (`/bin/sh` + `hello.sh` นอกจาก Python) |
| `bad_output` / `bad_interpreter` | 2 | CGI output ไม่มี header หรือ interpreter ไม่มีอยู่ → `502 Bad Gateway` |
| `timeout_and_no_zombie` | 4 | `infinite.py` ถูกฆ่าหลัง timeout, ปิด fd ครบ, `waitpid(..., WNOHANG) == -1` (ไม่เหลือ zombie) |
| `validate_script_security` | 5 | สคริปต์ปกติ `200`, ไม่มีไฟล์ `404`, directory `403`, symlink `403` |
| `server_epoll_cgi_io` | 7 | รัน `CgiSession` GET (`201` + multi `Set-Cookie`) และ `1.5 MB` POST ผ่าน `Server::pollOnce()` จริง |
| `server_epoll_timeout_504` | 4 | `Server::checkTimeouts()` trigger `onTimeout()` → คืน `504 Gateway Timeout` + ไม่มี zombie |
| `server_epoll_cancel` | 4 | `session.cancel()` กลางคัน → ไม่เรียก callback, เก็บกวาด child ไม่มี zombie, จำนวน open fd คงเดิม |

```sh
make test-cgi              # คอมไพล์และรันผ่าน Valgrind (43 OK, 0 KO)
make test-cgi DETAILS=1    # ดูรายละเอียด expected / actual ทุกเช็ก
```

---

## 6. คำถามยอดฮิตวัน Evaluation (Q&A)

1. **ทำไมต้อง `chdir()` ไปโฟลเดอร์ของสคริปต์ก่อน `execve()`?**
   - ตาม subject ข้อ CGI: *"The CGI should be run in the correct directory for relative path file access"* และส่ง `argv[1]` เป็นชื่อไฟล์ (`scriptBase`) เพื่อให้สคริปต์เปิดไฟล์ข้างเคียงแบบ relative path ได้ถูกต้อง
2. **ถ้าส่งไฟล์ใหญ่หลาย MB ให้ CGI ทำไมไม่ deadlock?**
   - เพราะตั้ง `O_NONBLOCK` ทั้งคู่และลงทะเบียนทั้ง `stdinFd` (`EPOLLOUT`) กับ `stdoutFd` (`EPOLLIN`) ใน `epoll` loop เดียวกัน จึงเขียนและอ่านสลับกันได้ตลอดเวลาโดยไม่รออีกฝั่ง
3. **ถ้า client ปิด connection ระหว่างที่ CGI กำลังรัน (เช่น `infinite.py`) จะเกิดอะไรขึ้น?**
   - `Connection` จะเรียก `CgiSession::cancel()` ซึ่งถอด pipe ออกจาก `Poller`, ส่ง `SIGKILL` + `waitpid` เก็บกวาด child ทันที, ปิด pipe fds ทั้งหมด, และยกเลิก callback เพื่อไม่ให้เรียกกลับไปยัง `Connection` ที่ถูกลบแล้ว
4. **ทำไมต้องตั้ง `FD_CLOEXEC` บนทุก socket และ pipe fd?**
   - เพื่อไม่ให้ child process หลัง `execve()` สืบทอด listening socket, client socket อื่น หรือ `epoll` fd ติดไปด้วย (ถ้า child ถือ write-end ของ pipe ค้างไว้ EOF จะไม่เกิดและจะเกิด fd leak)
