#!/usr/bin/env python3
import concurrent.futures
import os
import re
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time


def find_free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def write_config(port1, port2):
    fd, path = tempfile.mkstemp(prefix="webserv_test_", suffix=".conf")
    content = f"""server {{
    listen {port1};
    host 127.0.0.1;
    server_name first.local;
    root ./www;
    location / {{
        allow_methods GET;
    }}
}}

server {{
    listen {port1};
    host 127.0.0.1;
    server_name shared.local;
    root ./www;
    location / {{
        allow_methods GET;
    }}
}}

server {{
    listen {port2};
    host 127.0.0.1;
    server_name second.local;
    root ./www;
    location / {{
        allow_methods GET;
    }}
}}
"""
    with os.fdopen(fd, "w") as f:
        f.write(content)
    return path


def wait_for_port(port, proc, timeout=10.0):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        if proc.poll() is not None:
            raise RuntimeError(
                f"webserv exited prematurely with code {proc.returncode}"
            )
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.2) as s:
                s.close()
                return
        except OSError:
            time.sleep(0.05)
    raise RuntimeError(f"Timed out waiting for port {port}")


def send_http_get(port, host="localhost", timeout=5.0):
    with socket.create_connection(("127.0.0.1", port), timeout=timeout) as s:
        req = f"GET / HTTP/1.1\r\nHost: {host}\r\n\r\n".encode("ascii")
        s.sendall(req)
        chunks = []
        while True:
            data = s.recv(4096)
            if not data:
                break
            chunks.append(data)
        return b"".join(chunks)


def start_server(webserv, config_path, debug=False, valgrind=False):
    cmd = []
    if valgrind:
        cmd.extend([
            "valgrind",
            "--leak-check=full",
            "--show-leak-kinds=all",
            "--track-fds=yes",
        ])
    cmd.append(webserv)
    if debug:
        cmd.append("--debug")
    cmd.append(config_path)
    return subprocess.Popen(
        cmd,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )


def stop_server(proc, sig=signal.SIGINT, timeout=10.0):
    if proc.poll() is None:
        proc.send_signal(sig)
    return proc.communicate(timeout=timeout)


def test_multi_port_listen(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        wait_for_port(p2, proc)
        for port, host in ((p1, "first.local"), (p1, "shared.local"), (p2, "second.local")):
            resp = send_http_get(port, host)
            assert resp.startswith(b"HTTP/1.1 200 OK\r\n"), f"Bad status on {port}: {resp!r}"
            assert b"Hello, webserv!\n" in resp, f"Missing body on {port}: {resp!r}"
        out, err = stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0, f"rc={proc.returncode}, err={err}"
        assert "Stopping webserv..." in out
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_concurrent_clients(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        wait_for_port(p2, proc)
        ports = [p1, p2] * 10
        with concurrent.futures.ThreadPoolExecutor(max_workers=20) as ex:
            responses = list(ex.map(send_http_get, ports))
        for resp in responses:
            assert resp.startswith(b"HTTP/1.1 200 OK\r\n"), f"Bad response: {resp!r}"
            assert b"Hello, webserv!\n" in resp
        stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_fragmented_nonblocking_request(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        wait_for_port(p2, proc)

        slow = socket.create_connection(("127.0.0.1", p1), timeout=5.0)
        try:
            slow.sendall(b"GET / HTTP/1.1\r\n")
            time.sleep(0.1)
            # Fast client must complete immediately while slow client is still sending
            fast_resp = send_http_get(p2)
            assert fast_resp.startswith(b"HTTP/1.1 200 OK\r\n")

            slow.sendall(b"Host: first.local\r\n")
            time.sleep(0.1)
            slow.sendall(b"\r\n")
            chunks = []
            while True:
                data = slow.recv(4096)
                if not data:
                    break
                chunks.append(data)
            slow_resp = b"".join(chunks)
            assert slow_resp.startswith(b"HTTP/1.1 200 OK\r\n")
            assert b"Hello, webserv!\n" in slow_resp
        finally:
            slow.close()

        stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_dynamic_epollout_logging(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg, debug=True)
        wait_for_port(p1, proc)
        wait_for_port(p2, proc)

        # Open an idle connection, wait briefly, then send request
        idle = socket.create_connection(("127.0.0.1", p1), timeout=5.0)
        time.sleep(0.15)
        idle.close()

        resp = send_http_get(p2)
        assert resp.startswith(b"HTTP/1.1 200 OK\r\n")

        out, err = stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0, f"err={err}"
        enabled_count = out.count("EPOLLOUT enabled")
        assert enabled_count == 1, (
            f"Expected EPOLLOUT enabled exactly once (not on idle/probe), got {enabled_count}:\n{out}"
        )
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_half_closed_client(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        with socket.create_connection(("127.0.0.1", p1), timeout=5.0) as s:
            s.sendall(b"GET / HTTP/1.1\r\nHost: first.local\r\n\r\n")
            s.shutdown(socket.SHUT_WR)
            chunks = []
            while True:
                data = s.recv(4096)
                if not data:
                    break
                chunks.append(data)
            resp = b"".join(chunks)
            assert resp.startswith(b"HTTP/1.1 200 OK\r\n"), f"Bad half-close resp: {resp!r}"
            assert b"Hello, webserv!\n" in resp
        stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_abrupt_disconnect_sigpipe(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        for _ in range(5):
            s = socket.create_connection(("127.0.0.1", p1), timeout=5.0)
            s.setsockopt(
                socket.SOL_SOCKET,
                socket.SO_LINGER,
                struct.pack("ii", 1, 0),
            )
            s.sendall(b"GET / HTTP/1.1\r\nHost: first.local\r\n\r\n")
            s.close()
        time.sleep(0.1)
        resp = send_http_get(p2)
        assert resp.startswith(b"HTTP/1.1 200 OK\r\n")
        stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_bind_conflict_fail_fast(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    blocker = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    blocker.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    proc = None
    try:
        blocker.bind(("127.0.0.1", p1))
        blocker.listen(1)
        proc = start_server(webserv, cfg)
        out, err = proc.communicate(timeout=5.0)
        assert proc.returncode != 0, f"Expected non-zero exit on bind conflict, got 0\n{out}"
        assert "bind failed" in err, f"Expected bind failure message in stderr:\n{err}"
    finally:
        blocker.close()
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_clean_shutdown_sigint(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        out, err = stop_server(proc, signal.SIGINT, timeout=3.0)
        assert proc.returncode == 0, f"rc={proc.returncode}, err={err}"
        assert "Stopping webserv..." in out
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_clean_shutdown_sigterm(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        out, err = stop_server(proc, signal.SIGTERM, timeout=3.0)
        assert proc.returncode == 0, f"rc={proc.returncode}, err={err}"
        assert "Stopping webserv..." in out
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_no_errno_after_io_audit(_webserv):
    server_dir = os.path.join("src", "server")
    for name in ("Connection.cpp", "Server.cpp"):
        path = os.path.join(server_dir, name)
        with open(path, "r") as f:
            content = f.read()
        assert "errno" not in content, f"Found 'errno' in {path}"
    for name in ("Poller.cpp", "ListenSocket.cpp"):
        path = os.path.join(server_dir, name)
        with open(path, "r") as f:
            lines = f.readlines()
        for idx, line in enumerate(lines, 1):
            if "errno" in line and not line.lstrip().startswith("#include"):
                assert "strerror(errno)" in line, (
                    f"Unexpected errno control flow in {path}:{idx}: {line.strip()}"
                )


def test_valgrind_clean_shutdown(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg, valgrind=True)
        wait_for_port(p1, proc, timeout=15.0)
        wait_for_port(p2, proc, timeout=15.0)
        with concurrent.futures.ThreadPoolExecutor(max_workers=6) as ex:
            results = list(ex.map(send_http_get, [p1, p2, p1, p2]))
        for resp in results:
            assert resp.startswith(b"HTTP/1.1 200 OK\r\n")
        s = socket.create_connection(("127.0.0.1", p1), timeout=5.0)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        s.sendall(b"GET / HTTP/1.1\r\nHost: first.local\r\n\r\n")
        s.close()
        time.sleep(0.2)
        _out, err = stop_server(proc, signal.SIGINT, timeout=15.0)
        assert proc.returncode == 0, f"rc={proc.returncode}\n{err}"
        assert "in use at exit: 0 bytes in 0 blocks" in err, err
        assert "ERROR SUMMARY: 0 errors from 0 contexts" in err, err
        m = re.search(r"FILE DESCRIPTORS: (\d+) open \((\d+) inherited\) at exit\.", err)
        assert m, f"Missing FILE DESCRIPTORS summary:\n{err}"
        assert m.group(1) == m.group(2), f"Leaked fds:\n{err}"
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def test_inactivity_timeout_60s(webserv):
    p1, p2 = find_free_port(), find_free_port()
    cfg = write_config(p1, p2)
    proc = None
    try:
        proc = start_server(webserv, cfg)
        wait_for_port(p1, proc)
        s = socket.create_connection(("127.0.0.1", p1), timeout=68.0)
        try:
            start = time.monotonic()
            # Wait briefly to confirm it does not close early
            s.settimeout(2.0)
            try:
                data = s.recv(1024)
                assert data != b"", "Server closed idle connection too early (after <=2s)"
            except socket.timeout:
                pass
            # Now wait for the 60s inactivity disconnect
            s.settimeout(66.0)
            data = s.recv(1024)
            elapsed = time.monotonic() - start
            assert data == b"", f"Expected EOF from idle timeout, got {data!r}"
            assert 58.0 <= elapsed <= 65.0, f"Unexpected timeout elapsed={elapsed:.1f}s"
        finally:
            s.close()
        out, err = stop_server(proc, signal.SIGINT)
        assert proc.returncode == 0, f"err={err}"
        assert "Disconnecting idle client" in out, f"Missing timeout log:\n{out}"
    finally:
        if proc and proc.poll() is None:
            proc.kill()
            proc.wait()
        os.remove(cfg)


def main():
    args = sys.argv[1:]
    run_valgrind = False
    run_timeout = False
    details = False
    webserv = "./webserv"

    for arg in args:
        if arg == "--valgrind":
            run_valgrind = True
        elif arg == "--timeout":
            run_timeout = True
        elif arg in ("--details", "--verbose"):
            details = True
        elif arg in ("--compact", "--named"):
            details = False
        elif arg.startswith("-"):
            print(f"Unknown option: {arg}", file=sys.stderr)
            return 2
        else:
            webserv = arg

    if not os.path.isfile(webserv) or not os.access(webserv, os.X_OK):
        print(f"Cannot execute {webserv}. Run make first.", file=sys.stderr)
        return 2

    tests = [
        ("multi_port_listen", test_multi_port_listen),
        ("concurrent_clients", test_concurrent_clients),
        ("fragmented_nonblocking_request", test_fragmented_nonblocking_request),
        ("dynamic_epollout_logging", test_dynamic_epollout_logging),
        ("half_closed_client", test_half_closed_client),
        ("abrupt_disconnect_sigpipe", test_abrupt_disconnect_sigpipe),
        ("bind_conflict_fail_fast", test_bind_conflict_fail_fast),
        ("clean_shutdown_sigint", test_clean_shutdown_sigint),
        ("clean_shutdown_sigterm", test_clean_shutdown_sigterm),
        ("no_errno_after_io_audit", test_no_errno_after_io_audit),
    ]
    if run_valgrind:
        tests.append(("valgrind_clean_shutdown", test_valgrind_clean_shutdown))
    if run_timeout:
        tests.append(("inactivity_timeout_60s", test_inactivity_timeout_60s))

    name_width = max(len(name) for name, _ in tests)
    passed = 0
    failed = 0
    print("[webserv server]\n")
    for name, fn in tests:
        try:
            fn(webserv)
            passed += 1
            if details:
                print(f"{name}\n  Checks")
                print(f"    [OK] {'result':<21}  expected: pass")
                print(f"{'':32}actual:   pass\n")
            else:
                print(f"{name:<{name_width}}  {'1/1':>5}  [OK]")
        except Exception as exc:
            failed += 1
            if details:
                print(f"{name}\n  Checks")
                print(f"    [KO] {'result':<21}  expected: pass")
                print(f"{'':32}actual:   {exc}\n")
            else:
                print(f"{name:<{name_width}}  {'0/1':>5}  [KO]")
                print(f"  [KO] {exc}")

    if not details:
        print()
    print(f"{passed} OK, {failed} KO")
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
