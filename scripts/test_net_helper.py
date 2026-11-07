#!/usr/bin/env python3
"""
test_net_helper.py - Host-side peers for the net-stack shell commands
("test_tcp", "test_udp", "netstress", "socktcp", "sockudp").

Starts three always-on peers in one process:

  1. TCP server on :8888   (eastra connects as client, sends
     "hello eastra tcp", gets "pong")
  2. TCP client -> board :9999 (eastra listens as server; sends
     "ping-from-host", expects "pong-from-guest").  After a successful
     exchange it waits a moment and goes back to waiting for the next
     connection, so one helper instance serves any number of
     consecutive guest runs.
  3. UDP echo server on :7777 (echoes every datagram back)

Usage:

  QEMU (default, client via localhost hostfwd):
    python3 scripts/test_net_helper.py &
    cmake --build build/qemu_riscv64 --target qemu
    $ test_tcp / test_udp / socktcp / sockudp

  Real hardware (direct cable, board 192.168.10.10, Pi 192.168.10.1):
    python3 scripts/test_net_helper.py --board-ip 192.168.10.10 \
        --bind-ip 192.168.10.1
    $ test_tcp 192.168.10.1 / sockudp 192.168.10.1 / ...

  --bind-ip pins every socket to one local address: with several NICs
  sharing the subnet (e.g. Ethernet + Wi-Fi both on 192.168.10.0/24),
  Windows may route a wildcard socket's replies out the wrong
  interface, where the board is unreachable; a bound source address
  forces the packets out the interface that owns it (strong host
  model).  Always pass it on real hardware.

  Windows may prompt to allow python through the firewall on first
  run -- allow it, or add rules (admin PowerShell):

    New-NetFirewallRule -DisplayName eastra-test-net `
      -Direction Inbound -Action Allow -Protocol TCP -LocalPort 8888
    New-NetFirewallRule -DisplayName eastra-test-net-udp `
      -Direction Inbound -Action Allow -Protocol UDP -LocalPort 7777
"""
import argparse
import errno
import signal
import socket
import sys
import threading
import time

SRV_PORT = 8888   # host-side TCP server (eastra is client)
CLI_PORT = 9999   # host-side TCP client (eastra listens)
UDP_PORT = 7777   # host-side UDP echo server
STALL_PORT = 8889  # host-side HTTP stall server (truncation test)

BOARD_IP = "127.0.0.1"
BIND_IP = "0.0.0.0"

# Idle time after a successful client exchange: gives the guest's
# server phase time to tear its listener down before the next connect,
# or a forked child would linger on the guest's port.
EXCHANGE_IDLE = 3.0


def log(msg):
    ts = time.strftime("%H:%M:%S")
    print(f"[test_net_helper {ts}] {msg}", flush=True)


def bind_or_die(s, port, what):
    """Bind s to (BIND_IP, port) or exit.  A busy port is fatal: a
    half-started helper (server dead, client alive) is worse than no
    helper -- a second instance then fails its own bind the same way
    while the first keeps serving.  Fail loudly, name the fix."""
    try:
        s.bind((BIND_IP, port))
    except OSError as e:
        if e.errno == errno.EADDRINUSE:
            log(f"bind :{port} ({what}) failed: address already in use -- "
                f"another helper instance is probably still running; "
                f"stop it first (pkill -f test_net_helper.py) and retry")
        else:
            log(f"bind :{port} ({what}) failed: {e}")
        sys.exit(1)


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


def tcp_server(s):
    """Accept connections from eastra on :8888; verify the guest's
    data and reply with a pong.  s arrives pre-bound from main()."""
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

    Always-on peer: after a successful exchange it waits a moment and
    goes back to waiting for the next connection.  The guest only
    listens while a test's server phase runs, and a premature connect
    is answered with a RST (closed port), so retry the whole exchange
    until the guest is ready."""
    log(f"TCP client: waiting to connect to {BOARD_IP}:{CLI_PORT}")
    attempt = 0
    while True:
        attempt += 1
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind((BIND_IP, 0))  # force the source interface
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
                log(f"TCP client: waiting to connect to {BOARD_IP}:{CLI_PORT}")
                attempt = 0
                time.sleep(EXCHANGE_IDLE)
                continue
            log(f"  :{CLI_PORT} attempt {attempt}: got {data!r}, retrying")
        except OSError as e:
            # Idle noise while the board runs other tests: the guest
            # only listens during a test's server phase.  Log the
            # first failure (typo'd --board-ip etc.) then throttle
            # to every 10th attempt.
            if attempt == 1 or attempt % 10 == 0:
                log(f"  :{CLI_PORT} attempt {attempt} failed: {e}")
        s.close()
        time.sleep(1)


def udp_echo(s):
    """Echo every datagram received on :7777 back to its sender,
    logging each arrival.  s arrives pre-bound from main()."""
    s.settimeout(1.0)
    log(f"UDP echo server listening on :{UDP_PORT}")
    while True:
        try:
            data, addr = s.recvfrom(2048)
        except socket.timeout:
            continue
        except OSError:
            break
        log(f"  :{UDP_PORT} echo {len(data)} bytes from {addr[0]}:{addr[1]}: {data!r}")
        s.sendto(data, addr)


def stall_server(s):
    """HTTP stall server on :8889: sends a valid header plus a
    partial body, then holds the connection open in silence.  The
    board's eas_http_get() must time out and report failure -- a
    truncated body must never pose as a successful response."""
    s.settimeout(1.0)
    log(f"HTTP stall server listening on :{STALL_PORT}")
    while True:
        try:
            conn, _ = s.accept()
        except socket.timeout:
            continue
        except OSError:
            break
        try:
            conn.settimeout(2)
            conn.recv(512)  # the GET line is enough
            conn.sendall(b"HTTP/1.0 200 OK\r\nContent-Length: 4096\r\n"
                         b"Content-Type: text/plain\r\n\r\npartial")
            time.sleep(30)  # stall: no more bytes, no close
        except OSError:
            pass
        finally:
            try:
                conn.close()
            except OSError:
                pass


def main():
    global BOARD_IP, BIND_IP

    signal.signal(signal.SIGINT, lambda *_: sys.exit(0))

    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--board-ip", default=BOARD_IP,
                   help="board address for the client peer (default: %(default)s, "
                        "i.e. QEMU hostfwd on localhost; on a direct cable pass "
                        "the board IP, e.g. 192.168.10.10)")
    p.add_argument("--bind-ip", default=BIND_IP,
                   help="local address to pin all sockets to (default %(default)s; "
                        "on hardware pass the Pi's Ethernet IP so packets egress "
                        "the right interface)")
    args = p.parse_args()
    BOARD_IP = args.board_ip
    BIND_IP = args.bind_ip

    # Bind before announcing anything: if a port is taken, the run
    # dies here with a clear message instead of half-starting.
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    bind_or_die(srv, SRV_PORT, "TCP server")
    srv.listen(1)
    srv.settimeout(1.0)
    log(f"TCP server listening on :{SRV_PORT} (for eastra client)")

    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    bind_or_die(udp, UDP_PORT, "UDP echo")

    stall = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    stall.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    bind_or_die(stall, STALL_PORT, "HTTP stall")
    stall.listen(1)

    threads = [
        threading.Thread(target=tcp_server, args=(srv,), daemon=True),
        threading.Thread(target=tcp_client, daemon=True),
        threading.Thread(target=udp_echo, args=(udp,), daemon=True),
        threading.Thread(target=stall_server, args=(stall,), daemon=True),
    ]
    for t in threads:
        t.start()

    log("All peers started.  Now run on the board:")
    log("  test_tcp / test_udp / socktcp / sockudp [ip]")
    log("Press Ctrl-C to stop.\n")

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        log("Shutting down.")
        sys.exit(0)


if __name__ == "__main__":
    main()
