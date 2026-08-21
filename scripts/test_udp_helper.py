#!/usr/bin/env python3
"""
test_udp_helper.py - UDP echo server for the "test_udp" shell command.

Listens on :7777 and echoes back any datagram received.  The guest
sends to 10.0.2.2:7777 (QEMU user-network host alias).

Usage:

  python3 scripts/test_udp_helper.py &
  cmake --build build/qemu_riscv64 --target qemu
  $ test_udp
"""
import socket
import sys
import signal
import time

PORT = 7777


def log(msg):
    ts = time.strftime("%H:%M:%S")
    print(f"[test_udp_helper {ts}] {msg}", flush=True)


def main():
    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", PORT))
    s.settimeout(1.0)
    log(f"UDP echo server listening on :{PORT}")
    log("Run: cmake --build build/qemu_riscv64 --target qemu")
    log("Then type: test_udp")
    log("Press Ctrl-C to stop.\n")

    while True:
        try:
            data, addr = s.recvfrom(2048)
            s.sendto(data, addr)
        except socket.timeout:
            continue
        except OSError:
            break


if __name__ == "__main__":
    main()
