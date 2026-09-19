#!/usr/bin/env python3
"""
test_tcp_helper.py - Host-side peers for the "test_tcp" shell command.

Starts two TCP peers:

  1. TCP server on :8888            (eastra connects as client)
  2. TCP client -> board :9999      (connects to eastra as server;
     QEMU: via hostfwd tcp::9999-:9999 on localhost, hardware: straight
     to the board IP)

Usage:

  QEMU (default, client via localhost hostfwd):
    python3 scripts/test_tcp_helper.py &
    cmake --build build/qemu_riscv64 --target qemu
    $ test_tcp

  Real hardware (direct cable, board 192.168.1.10, PC 192.168.1.5):
    python3 scripts/test_tcp_helper.py --board-ip 192.168.1.10
    $ test_tcp 192.168.1.5
"""
import argparse
import socket
import threading
import time
import sys
import signal

SRV_PORT = 8888   # host-side server (eastra is client)
CLI_PORT = 9999   # guest-side server (eastra is server, via hostfwd)

BOARD_IP = "127.0.0.1"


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
    """Connect to eastra's :9999 (hostfwd on localhost, or the board
    IP directly on real hardware).

    The guest only listens once the test_tcp server test runs, and a
    premature connect is answered with a RST (closed port), so retry
    the whole exchange until the guest is ready."""
    log(f"TCP client: waiting to connect to {BOARD_IP}:{CLI_PORT}")
    for attempt in range(1, 31):
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(2)
        try:
            s.connect((BOARD_IP, CLI_PORT))
            s.sendall(b"ping-from-host")
            expected = b"pong-from-guest"
            data = recv_exact(s, expected)
            if data == expected:
                log(f"  :{CLI_PORT} received {len(data)} bytes (ok): {data!r}")
                s.close()
                log(f"  :{CLI_PORT} connection closed")
                return
            log(f"  :{CLI_PORT} attempt {attempt}: got {data!r}, retrying")
        except OSError as e:
            log(f"  :{CLI_PORT} attempt {attempt} failed: {e}")
        s.close()
        time.sleep(1)
    log(f"  gave up connecting to {BOARD_IP}:{CLI_PORT} after 30 attempts")


def main():
    global BOARD_IP

    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--board-ip", default=BOARD_IP,
                   help="board address for the client peer (default: %(default)s, "
                        "i.e. QEMU hostfwd on localhost; on a direct cable pass "
                        "the board IP, e.g. 192.168.1.10)")
    args = p.parse_args()
    BOARD_IP = args.board_ip

    threads = [
        threading.Thread(target=tcp_server, daemon=True),
        threading.Thread(target=tcp_client, daemon=True),
    ]
    for t in threads:
        t.start()

    log("All peers started.  Now run:")
    if BOARD_IP == "127.0.0.1":
        log("  cmake --build build/qemu_riscv64 --target qemu")
        log("  (then type 'test_tcp' at the $ prompt)")
    else:
        log(f"  (on the board:) test_tcp <this-pc-ip>")
    log("Press Ctrl-C to stop.\n")

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        log("Shutting down.")
        sys.exit(0)


if __name__ == "__main__":
    main()
