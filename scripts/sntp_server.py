#!/usr/bin/env python3
"""Minimal SNTP server for the lvgl_studio clock sync.

Fallback peer for hosts without an NTP server of their own (a
Windows PC: its time service owns udp/123, hence the 8123 default).
The lab Raspberry Pi instead serves the standard udp/123 through
system chronyd -- see the sample README; no script needed there.

Run this on the host the board is direct-cabled to:

    python sntp_server.py            # listens on UDP 0.0.0.0:8123
    python sntp_server.py 9000       # custom port (pair with
                                     # CONFIG_SAMPLE_LVGL_STUDIO_SNTP_PORT)

Port 8123 by default: a leftover from when the peer was a Windows
PC (its time service owns udp/123 there).  On the Pi udp/123 is
free -- "python sntp_server.py 123" serves the standard port.

Answers every SNTPv4 client request with the host's UTC time.
"""

import errno
import socket
import sys
import time

NTP_EPOCH_1970 = 2208988800  # seconds between 1900 and 1970


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8123
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.bind(("0.0.0.0", port))
    except OSError as e:
        # A busy port is fatal -- say so in one line instead of a
        # traceback; a second instance almost always means the first
        # one is still running somewhere.
        if e.errno == errno.EADDRINUSE:
            print(f"sntp_server: udp/{port} already in use -- another "
                  f"sntp_server instance is probably still running; "
                  f"stop it first (pkill -f sntp_server.py) and retry",
                  flush=True)
        else:
            print(f"sntp_server: bind udp/{port} failed: {e}", flush=True)
        sys.exit(1)
    print(f"sntp_server: listening on udp/{port} -- Ctrl+C to stop", flush=True)

    while True:
        data, addr = s.recvfrom(1024)
        if len(data) < 48:
            continue
        now = time.time()
        secs = int(now) + NTP_EPOCH_1970
        frac = int((now - int(now)) * 2**32)
        resp = bytearray(48)
        resp[0] = 0x24  # LI=0, VN=4, Mode=4 (server)
        resp[1] = 1     # stratum 1
        resp[2] = 4     # poll
        resp[3] = 250   # precision (2^-6 s, -6 as unsigned byte)
        resp[12:16] = b"LOCL"
        # RFC 4330: originate timestamp echoes the request's
        # transmit timestamp (bytes 40..43) -- the client validates
        # it as a nonce.
        resp[16:20] = data[40:44]
        resp[40:44] = secs.to_bytes(4, "big")  # transmit timestamp
        resp[44:48] = frac.to_bytes(4, "big")
        s.sendto(bytes(resp), addr)
        print(f"sntp_server: answered {addr[0]}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
