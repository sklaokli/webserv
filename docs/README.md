# Webserv Documentation

Internal engineering documentation for **webserv** — covering architecture, module design, 42 subject compliance, testing, and peer-evaluation preparation.

*(Intentionally kept separate from the root [README.md](../README.md) so `docs/` and `tests/` can be stripped cleanly for 42 Vogsphere submission.)*

---

## Directory Layout

```text
docs/
├── README.md              # Documentation index and module status (this file)
├── architecture.md        # System architecture, request lifecycle & 42 constraints
├── testing.md             # Test suites, TestHarness, fixtures & Valgrind workflow
├── evaluation.md          # Consolidated 42 peer-evaluation checklist & Q&A
└── modules/
    ├── config.md          # #2 — Configuration Parser & Base Utilities
    ├── server.md          # #6 — Epoll Poller, Sockets & Server Event Loop
    ├── router.md          # #8 — URL Router, Static Files, AutoIndex & HttpResponse
    ├── uploads.md         # #9 — File Uploads (POST), PUT & DELETE Handler
    └── cgi.md             # #7 — CGI Subprocess Engine (RFC 3875) & CgiSession
```

---

## Core Guides

| Document | Focus |
| :--- | :--- |
| [architecture.md](./architecture.md) | End-to-end request pipeline, ownership boundaries, C++98 rules, and 42 subject v24.1 constraints |
| [testing.md](./testing.md) | Running all 7 suites (`378` checks), `tests/tests.mk`, `tests/run_tests.sh`, `TestHarness`, and Valgrind |
| [evaluation.md](./evaluation.md) | Peer-evaluation walkthrough, key design justifications, and common defense questions |

---

## Module Reference

| Issue | Module | Owner | Source | Documentation | Status |
| :---: | :--- | :---: | :--- | :--- | :---: |
| **#2** | Configuration Parser & Utilities | `sklaokli` | `include/config/`, `src/config/`, `src/utils/` | [modules/config.md](./modules/config.md) | Ready |
| **#5** | HTTP/1.1 Request Parser & Connection Wiring | `pibasri` | `include/http/`, `src/http/` | *(add `modules/http-parser.md`)* | Pending |
| **#6** | Epoll Poller & Socket Networking | `pibasri` | `include/server/`, `src/server/` | [modules/server.md](./modules/server.md) | Ready |
| **#7** | CGI Subprocess Engine (RFC 3875) | `sklaokli` | `include/cgi/`, `src/cgi/` | [modules/cgi.md](./modules/cgi.md) | Ready |
| **#8** | URL Router, Static Files & AutoIndex | `pkhienko` | `include/http/`, `src/http/` | [modules/router.md](./modules/router.md) | Ready |
| **#9** | File Uploads (`POST`), `PUT` & `DELETE` | `pkhienko` | `include/http/`, `src/http/` | [modules/uploads.md](./modules/uploads.md) | Ready |
| **#10** | Bonus — Cookies & Session Management | Team | *(deferred)* | *(add `modules/sessions.md`)* | Deferred |

> **Pre-evaluation hardening backlog:** Tracked in GitHub **Issue #53** (event-loop per-fd exception handling, CGI stdout size cap, PID-reaping race, `Utils::readFile()` regular-file guard) — scheduled once **#5** is merged.

---

## Conventions for New Module Docs

Keep new files in `docs/modules/` in lowercase kebab-case and follow the shared section template:

1. **Scope & Boundaries** — inputs, outputs, and responsibilities owned by sibling modules
2. **Files & Architecture** — header/source table plus Mermaid diagram
3. **Key Design Decisions** — core algorithms, edge cases, and invariants
4. **42 Compliance & Security** — C++98 rules, external functions, leak/fd/crash safety
5. **Testing** — test suite commands and coverage summary
