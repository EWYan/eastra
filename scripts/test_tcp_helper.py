#!/usr/bin/env python3
"""
test_tcp_helper.py - Host-side peers for the "test_tcp" shell command.

Starts two TCP peers:

  1. TCP server on :8888            (eastra connects as client)
  2. TCP client -> localhost:9999   (connects to eastra as server,
     via QEMU hostfwd tcp::9999-:9999)

Usage:

  python3 scripts/test_tcp_helper.py &
  cmake --build build/qemu_riscv64 --target qemu
  $ test_tcp
"""
import socket
import threading
import time
import sys
import signal

SRV_PORT = 8888   # host-side server (eastra is client)
CLI_PORT = 9999   # guest-side server (eastra is server, via hostfwd)


def log(msg):
    ts = time.strftime("%H:%M:%S")
    print(f"[test_tcp_helper {ts}] {msg}", flush=True)


def recv_exact(conn, expected):
    """Receive exactly len(expected) bytes; return what arrived."""
    data = b""
    try:
        while len(data) < len(expected):
            chunk = conn.recv(len(expected) - len(data))
            if not chunk:
                break
            data += chunk
    except socket.timeout:
        pass
    return data


def tcp_server():
    """Accept connections from eastra on :8888; verify the guest's
    data and reply with a pong."""
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", SRV_PORT))
    s.listen(1)
    s.settimeout(1.0)
    log(f"TCP server listening on :{SRV_PORT} (for eastra client)")
    while True:
        try:
            conn, _ = s.accept()
        except socket.timeout:
            continue
        except OSError:
            break
        log(f"  :{SRV_PORT} accepted connection from eastra")
        conn.settimeout(10)
        expected = b"hello eastra tcp"
        data = recv_exact(conn, expected)
        if data == expected:
            log(f"  :{SRV_PORT} received {len(data)} bytes (ok): {data!r}")
            try:
                conn.sendall(b"pong")
            except OSError:
                pass
        else:
            log(f"  :{SRV_PORT} received {len(data)} bytes (unexpected): {data!r}")
        try:
            conn.recv(1)  # wait for the guest to go away
        except OSError:
            pass
        conn.close()
        log(f"  :{SRV_PORT} connection closed")


def tcp_client():
    """Connect to eastra's :9999 via QEMU hostfwd."""
    log(f"TCP client: waiting to connect to localhost:{CLI_PORT}")
    for attempt in range(1, 31):
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(2)
        try:
            s.connect(("127.0.0.1", CLI_PORT))
            log(f"  connected to localhost:{CLI_PORT} (attempt {attempt})")
            s.settimeout(10)
            try:
                s.sendall(b"ping-from-host")
                expected = b"pong-from-guest"
                data = recv_exact(s, expected)
                if data == expected:
                    log(f"  :{CLI_PORT} received {len(data)} bytes (ok): {data!r}")
                else:
                    log(f"  :{CLI_PORT} received {len(data)} bytes (unexpected): {data!r}")
            except OSError as e:
                log(f"  :{CLI_PORT} exchange failed: {e}")
            s.close()
            log(f"  :{CLI_PORT} connection closed")
            return
        except (ConnectionRefusedError, socket.timeout, OSError):
            s.close()
            time.sleep(1)
    log(f"  gave up connecting to localhost:{CLI_PORT} after 30 attempts")


def main():
    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    threads = [
        threading.Thread(target=tcp_server, daemon=True),
        threading.Thread(target=tcp_client, daemon=True),
    ]
    for t in threads:
        t.start()

    log("All peers started.  Now run:")
    log("  cmake --build build/qemu_riscv64 --target qemu")
    log("  (then type 'test_tcp' at the $ prompt)")
    log("Press Ctrl-C to stop.\n")

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        log("Shutting down.")
        sys.exit(0)


if __name__ == "__main__":
    main()
