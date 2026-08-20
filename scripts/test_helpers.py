#!/usr/bin/env python3
"""
test_helpers.py - Start host-side helper servers for test_kernel.

The on-wire net tests in test_net.c need three host-side peers:

  1. UDP echo server on :7777       (test_udp_echo)
  2. TCP server on :8888            (test_tcp_client_handshake)
  3. TCP client -> localhost:9999   (test_tcp_server_handshake, via QEMU hostfwd)

Usage:

  # Terminal 1: start helpers (blocking, Ctrl-C to stop)
  python3 scripts/test_helpers.py

  # Terminal 2: build & boot, then type "test_kernel"
  cmake -B build/qemu_riscv64 -DBOARD=qemu_riscv64 -GNinja
  cmake --build build/qemu_riscv64
  cmake --build build/qemu_riscv64 --target qemu

Or combine into one line:

  python3 scripts/test_helpers.py &  cmake --build build/qemu_riscv64 --target qemu

Then type "test_kernel" at the shell prompt.

Timing notes
------------
- The UDP echo server runs forever (until Ctrl-C).
- The TCP server on :8888 accepts one connection and holds it for 10s
  -- long enough for test_tcp_client_handshake (5s timeout).
- The TCP client to :9999 starts retrying at t+6s. The test suite takes
  roughly 5-8s to reach test_tcp_server_handshake; the retry loop
  covers the 5s listen window so the SYN arrives in time.

All three helpers are robust to QEMU not being up yet (timeouts / retries).
"""
import socket
import threading
import time
import sys
import signal


# ---- Config ---------------------------------------------------------------

UDP_ECHO_PORT = 7777
TCP_SRV_PORT  = 8888
TCP_CLI_PORT  = 9999          # QEMU hostfwd target

# Delay before the :9999 client starts retrying.  The test suite needs
# ~5-8s to run through thread/sem/mm/sched/mutex/event/msgq + the
# earlier net tests before test_tcp_server_handshake begins listening.
TCP_CLI_DELAY_SEC = 6

# How many seconds the :8888 server keeps the accepted connection alive.
TCP_SRV_HOLD_SEC  = 10

# Max retries for the :9999 client (each with a 2s timeout).
TCP_CLI_RETRIES = 10


# ---- Helpers --------------------------------------------------------------

def log(msg):
    ts = time.strftime("%H:%M:%S")
    print(f"[test_helpers {ts}] {msg}", flush=True)


# ---- 1. UDP echo server (port 7777) ---------------------------------------

def udp_echo_server():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", UDP_ECHO_PORT))
    s.settimeout(1.0)
    log(f"UDP echo server listening on :{UDP_ECHO_PORT}")
    while True:
        try:
            data, addr = s.recvfrom(2048)
            s.sendto(data, addr)
        except socket.timeout:
            continue
        except OSError:
            break


# ---- 2. TCP server (port 8888) --------------------------------------------

def tcp_server():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", TCP_SRV_PORT))
    s.listen(1)
    s.settimeout(1.0)
    log(f"TCP server listening on :{TCP_SRV_PORT} (for eastra client)")
    while True:
        try:
            conn, _ = s.accept()
            log(f"  :{TCP_SRV_PORT} accepted connection from eastra")
            conn.settimeout(TCP_SRV_HOLD_SEC)
            # Hold the connection open so the guest sees ESTABLISHED.
            try:
                conn.recv(1)
            except socket.timeout:
                pass
            finally:
                conn.close()
                log(f"  :{TCP_SRV_PORT} connection closed")
        except socket.timeout:
            continue
        except OSError:
            break


# ---- 3. TCP client -> localhost:9999 (QEMU hostfwd) -----------------------

def tcp_client():
    log(f"TCP client: waiting {TCP_CLI_DELAY_SEC}s before connecting to "
        f"localhost:{TCP_CLI_PORT}")
    time.sleep(TCP_CLI_DELAY_SEC)
    for attempt in range(1, TCP_CLI_RETRIES + 1):
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(2)
        try:
            s.connect(("127.0.0.1", TCP_CLI_PORT))
            log(f"  connected to localhost:{TCP_CLI_PORT} "
                f"(attempt {attempt})")
            # Hold the connection so the guest sees ESTABLISHED.
            time.sleep(5)
            s.close()
            log(f"  :{TCP_CLI_PORT} connection closed")
            return
        except (ConnectionRefusedError, socket.timeout, OSError):
            s.close()
            time.sleep(1)
    log(f"  gave up connecting to localhost:{TCP_CLI_PORT} "
        f"after {TCP_CLI_RETRIES} attempts")


# ---- main -----------------------------------------------------------------

def main():
    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    threads = [
        threading.Thread(target=udp_echo_server,  daemon=True),
        threading.Thread(target=tcp_server,        daemon=True),
        threading.Thread(target=tcp_client,        daemon=True),
    ]
    for t in threads:
        t.start()

    log("All helpers started.  Now run:")
    log("  cmake --build build/qemu_riscv64 --target qemu")
    log("  (then type 'test_kernel' at the $ prompt)")
    log("Press Ctrl-C to stop.\n")

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        log("Shutting down.")
        sys.exit(0)


if __name__ == "__main__":
    main()
