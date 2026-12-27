# Testing Guide

This guide documents the test layout, runner architecture, shared `TestHarness`, fixture strategy, and Valgrind verification for **webserv**.

---

## Test Layout

Every module follows the same convention: `test_*.{cpp,sh,py}` alongside a local `fixtures/` directory.

```text
tests/
├── tests.mk                 # test-* Make targets (loaded via -include in root Makefile)
├── run_tests.sh             # Single source of truth for running and summarizing all suites
├── common/
│   ├── TestHarness.hpp      # Shared C++98 assertion, output-formatting & filesystem helpers
│   └── TestHarness.cpp
├── config/
│   ├── test_config.sh       # Config CLI & validation tests (121 checks)
│   └── fixtures/            # valid/ (4), invalid/ (48)
├── http/
│   ├── test_router.cpp      # Router, static files, AutoIndex, HttpResponse (81 checks)
│   ├── test_upload.cpp      # POST/PUT/DELETE, MultipartParser, limits (70 checks)
│   └── fixtures/            # router.conf.in, upload.conf.in, router/, upload/, requests/, www/
├── cgi/
│   ├── test_cgi.cpp         # Standalone CgiHandler + Server/epoll CgiSession (48 checks)
│   └── fixtures/            # server.conf.in, hello.py, echo.py, infinite.py, oversize.py, hello.sh, ...
└── server/
    ├── test_poller.cpp      # Poller epoll wrapper unit tests (17 checks)
    ├── test_connection.cpp  # ListenSocket & Connection unit tests (41 checks)
    ├── test_server.py       # Live-server E2E, signals & Valgrind fd/leak checks (11 checks)
    └── fixtures/            # connection.conf.in, server.conf.in, www/index.html
```

---

## Commands

| Command | What It Runs |
| :--- | :--- |
| `make test` | All 7 suites under Valgrind (including live-server `--valgrind`) + summary report |
| `make test DETAILS=1` | All 7 suites with per-check `expected` / `actual` lines |
| `make test-config` | Config parser suite (`121` checks) |
| `make test-http` | `test-router` (`81`) + `test-upload` (`70`) |
| `make test-cgi` | CGI & `CgiSession` suite (`48` checks) |
| `make test-server` | `test-poller` (`17`) + `test-connection` (`41`) + `test-server-e2e` (`10`) |
| `make test-valgrind` | Live server E2E under `valgrind --track-fds=yes` (`11` checks) |
| `python3 tests/server/test_server.py --timeout ./webserv` | Includes the 60-second idle-client timeout test (omitted from default `make test` for speed) |

All targets accept `DETAILS=1` and `DEBUG=1` (e.g. `make -j re DEBUG=1 && make test DEBUG=1`).

---

## Unified Output Format

All suites (`sh`, C++, and Python) emit the same output structure:

- **Compact mode (default):** `<case_name>  <passed>/<total>  [OK|KO]` (fixed column width; failing checks print `[KO] label (expected: ..., actual: ...)` directly underneath).
- **Details mode (`DETAILS=1`):** Prints every individual check with `expected:` and `actual:`.
- **Summary report (`make test`):**

```text
[webserv summary]

config       121 OK,  0 KO  [OK]
router        81 OK,  0 KO  [OK]
upload        70 OK,  0 KO  [OK]
cgi           48 OK,  0 KO  [OK]
poller        17 OK,  0 KO  [OK]
connection    41 OK,  0 KO  [OK]
server        11 OK,  0 KO  [OK]

Total: 389 OK, 0 KO (7/7 suites passed)
```

---

## Fixture & Valgrind Design

1. **Read-only tracked fixtures:** `test_router.cpp` and `test_upload.cpp` copy static fixture trees from `tests/http/fixtures/` into `/tmp/webserv_*_<pid>` via `TestHarness::copyTree()` and clean up automatically in their destructors.
2. **Dynamic config templates (`.conf.in`):** `TestHarness::renderTemplate()` substitutes placeholders such as `{{ROOT}}` and `{{PORT}}` so suites never collide on ports or hardcoded paths.
3. **Runtime-only OS artifacts:** Symlinks, FIFOs (`mkfifo`), and restrictive modes (`0000`/`0500`/`0600`) are created inside `/tmp` at runtime because Git cannot store FIFOs or arbitrary permission bits.
4. **Strict Valgrind gating:** `tests/run_tests.sh` runs every C++ and config binary under `valgrind --error-exitcode=42`. Any leak or memory error marks the suite `[KO] (valgrind)` and fails CI with exit code `1`.
5. **Clean submission separation:** The root [Makefile](../Makefile) loads [tests/tests.mk](../tests/tests.mk) with `-include`, so removing `tests/` and `docs/` for 42 Vogsphere submission never breaks `make`.

---

## Adding a New Test Suite (e.g. `test_request.cpp` for `#5`)

1. Create `tests/http/test_request.cpp` using [TestHarness.hpp](../tests/common/TestHarness.hpp) and place sample payloads under `tests/http/fixtures/`.
2. Register the source in `TEST_FMT_FILES`, add its build rule and phony target in [tests/tests.mk](../tests/tests.mk).
3. Add the suite to `exec_suite()` and the suite list in [tests/run_tests.sh](../tests/run_tests.sh).
4. Verify with `make format && make -j re DEBUG=1 && make test DEBUG=1`.
