#!/usr/bin/env python3
"""
test_udp_helper.py - UDP echo server for the "test_udp" shell command.

Listens on :7777 and echoes back any datagram received, logging every
arrival (so a silent window while the board reports "no echo reply"
means the datagrams are not reaching the PC at all -- usually the
Windows firewall blocking inbound UDP for python).

Usage:

  QEMU:   python3 scripts/test_udp_helper.py &
          cmake --build build/qemu_riscv64 --target qemu
          $ test_udp

  cable:  python3 scripts/test_udp_helper.py --bind-ip <pc-eth-ip>
          $ test_udp <pc-ip>          (on the board)

  --bind-ip pins the socket to one local address: with several NICs
  sharing the subnet (e.g. Ethernet + Wi-Fi both on 192.168.1.0/24),
  Windows may route a wildcard socket's replies out the wrong
  interface, where the board is unreachable; a bound source address
  forces the reply out the interface that owns it (strong host
  model).  Always pass it on real hardware.

  Windows may prompt to allow python through the firewall on first
  run -- allow it, or add a rule (admin PowerShell):

    New-NetFirewallRule -DisplayName eastra-test-udp `
      -Direction Inbound -Action Allow -Protocol UDP -LocalPort 7777
"""
import argparse
import socket
import sys
import signal
import time

PORT = 7777
BIND_IP = "0.0.0.0"


def log(msg):
    ts = time.strftime("%H:%M:%S")
    print(f"[test_udp_helper {ts}] {msg}", flush=True)


def main():
    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--bind-ip", default=BIND_IP,
                   help="local address to bind (default %(default)s; on hardware pass the "
                        "PC's Ethernet IP so replies egress the right interface)")
    args = p.parse_args()

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind((args.bind_ip, PORT))
    s.settimeout(1.0)
    log(f"UDP echo server listening on {args.bind_ip}:{PORT}")
    log("Run: cmake --build build/qemu_riscv64 --target qemu")
    log("Then type: test_udp")
    log("Press Ctrl-C to stop.\n")

    while True:
        try:
            data, addr = s.recvfrom(2048)
            log(f"echo {len(data)} bytes from {addr[0]}:{addr[1]}: {data[:32]!r}")
            s.sendto(data, addr)
        except ConnectionResetError:
            # Windows: a previous sendto hit a closed UDP port and the
            # ICMP port-unreachable surfaces HERE on the next recvfrom
            # (WSAECONNRESET).  Not fatal for a UDP server: keep going.
            continue
        except socket.timeout:
            continue
        except OSError:
            break


if __name__ == "__main__":
    main()
