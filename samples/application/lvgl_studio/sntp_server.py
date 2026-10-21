#!/usr/bin/env python3
"""Minimal SNTP server for the lvgl_studio clock sync.

Run this on the PC the board is direct-cabled to:

    python sntp_server.py            # listens on UDP 0.0.0.0:8123
    python sntp_server.py 9000       # custom port (pair with
                                     # CONFIG_SAMPLE_LVGL_STUDIO_SNTP_PORT)

Port 8123 by default: the Windows Time service usually owns
udp/123, and taking it would need admin rights.  Windows Firewall
will prompt on first run -- allow it (or add an inbound UDP rule
for python.exe as admin).

Answers every SNTPv4 client request with the host's UTC time.
"""

import socket
import sys
import time

NTP_EPOCH_1970 = 2208988800  # seconds between 1900 and 1970


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8123
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("0.0.0.0", port))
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
        resp[3] = 250    # precision (2^-6 s, -6 as unsigned byte)
        resp[12:16] = b"LOCL"
        resp[40:44] = secs.to_bytes(4, "big")  # transmit timestamp
        resp[44:48] = frac.to_bytes(4, "big")
        s.sendto(bytes(resp), addr)
        print(f"sntp_server: answered {addr[0]}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
