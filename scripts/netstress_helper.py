#!/usr/bin/env python3
"""
netstress_helper.py - Pi-side peer for the "netstress" shell command.

Three roles matching the board-side subcommands (board 192.168.10.10,
Pi 192.168.10.1 on a direct cable):

  sink    count datagrams flooded by  netstress tx    (port 9998)
  flood   blast datagrams at          netstress rx    (port 9999)
  echoer  echo sequence payloads for  netstress echo  (port 7777)

Every role stops by itself after --time seconds; sink prints the
received count for comparison with the board-side "sent" number.

Usage:
  python scripts/netstress_helper.py sink   [--time 25]
  python scripts/netstress_helper.py flood  [--time 8] [--rate 5000]
  python scripts/netstress_helper.py echoer [--time 25]
"""
import argparse
import signal
import socket
import sys
import time

BOARD = "192.168.10.10"
SINK_PORT = 9998
FLOOD_PORT = 9999
ECHO_PORT = 7777
FLOOD_PAYLOAD = b"\xA5" * 1400


def log(role, msg):
    print(f"[{role} {time.strftime('%H:%M:%S')}] {msg}", flush=True)


def make_sock(role, bind_port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4 << 20)
    s.bind(("", bind_port))
    s.settimeout(0.5)
    return s


def run_sink(args):
    s = make_sock("sink", SINK_PORT)
    n = 0
    total = 0
    t_end = time.time() + args.time
    log("sink", f"listening on :{SINK_PORT} for {args.time}s...")
    while time.time() < t_end:
        try:
            data, addr = s.recvfrom(2048)
        except socket.timeout:
            continue
        n += 1
        total += len(data)
    log("sink", f"received {n} datagrams, {total} bytes "
                f"(avg {total / max(n, 1):.0f} B each)")


def run_flood(args):
    s = make_sock("flood", 0)
    n = 0
    t_end = time.time() + args.time
    interval = 1.0 / args.rate if args.rate else 0.0
    next_t = time.time()
    log("flood", f"flooding {BOARD}:{FLOOD_PORT} at ~{args.rate or 'max'} "
                 f"pps for {args.time}s...")
    while time.time() < t_end:
        try:
            s.sendto(FLOOD_PAYLOAD, (BOARD, FLOOD_PORT))
            n += 1
        except BlockingIOError:
            pass  # local send buffer full; keep trying
        if interval:
            next_t += interval
            delay = next_t - time.time()
            if delay > 0:
                time.sleep(delay)
    log("flood", f"sent {n} datagrams of {len(FLOOD_PAYLOAD)} B")


def run_echoer(args):
    s = make_sock("echoer", ECHO_PORT)
    n = 0
    t_end = time.time() + args.time
    log("echoer", f"echoing on :{ECHO_PORT} for {args.time}s...")
    while time.time() < t_end:
        try:
            data, addr = s.recvfrom(2048)
        except socket.timeout:
            continue
        s.sendto(data, addr)
        n += 1
    log("echoer", f"echoed {n} datagrams")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("role", choices=["sink", "flood", "echoer"])
    p.add_argument("--time", type=float, default=25.0,
                   help="seconds to run (default 25)")
    p.add_argument("--rate", type=int, default=0,
                   help="flood packets/s, 0 = max (default 0)")
    args = p.parse_args()

    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))
    {"sink": run_sink, "flood": run_flood, "echoer": run_echoer}[args.role](args)


if __name__ == "__main__":
    main()
