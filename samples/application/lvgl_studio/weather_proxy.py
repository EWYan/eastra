#!/usr/bin/env python3
"""Minimal weather proxy for the lvgl_studio display.

The board does one plain HTTP GET to http://<peer>:8080/ and scans
the response body for the open-meteo field names (weather.c:
temperature_2m, relative_humidity_2m, wind_speed_10m,
weather_code) -- so this proxy simply fronts open-meteo.com's
current-conditions JSON over HTTPS (the board stack speaks plain
HTTP only) and relays the body verbatim.

Run this on the host the board is direct-cabled to (it needs
internet access itself, e.g. over Wi-Fi):

    python weather_proxy.py            # listens on TCP 0.0.0.0:8080

Answers are cached for 10 minutes: the board polls every 30 min,
but a cache keeps repeated fetches (reboots, retries) off the
upstream API.
"""

import errno
import json
import socket
import sys
import time
import urllib.request

# Shanghai
LAT = 31.2304
LON = 121.4737

UPSTREAM = ("https://api.open-meteo.com/v1/forecast"
            f"?latitude={LAT}&longitude={LON}"
            "&current=temperature_2m,relative_humidity_2m,"
            "wind_speed_10m,weather_code")
CACHE_TTL = 600  # seconds

cached_body = b""
cached_at = 0.0


def fetch():
    global cached_body, cached_at
    if cached_body and time.time() - cached_at < CACHE_TTL:
        return cached_body
    with urllib.request.urlopen(UPSTREAM, timeout=10) as r:
        body = r.read()
    json.loads(body)  # validate; an error page must not reach the board
    cached_body = body
    cached_at = time.time()
    return body


def handle(conn, addr):
    try:
        req = conn.recv(1024)
        if not req.startswith(b"GET"):
            return
        body = fetch()
        head = ("HTTP/1.0 200 OK\r\n"
                "Content-Type: application/json\r\n"
                f"Content-Length: {len(body)}\r\n"
                "Connection: close\r\n\r\n").encode()
        conn.sendall(head + body)
    except OSError as e:
        print(f"weather_proxy: {addr[0]}: {e}", flush=True)
    finally:
        conn.close()


def main():
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        srv.bind(("0.0.0.0", 8080))
    except OSError as e:
        if e.errno == errno.EADDRINUSE:
            print("weather_proxy: tcp/8080 already in use -- another "
                  "instance (or a local dev server) is probably still "
                  "running; stop it first and retry", flush=True)
        else:
            print(f"weather_proxy: bind tcp/8080 failed: {e}", flush=True)
        sys.exit(1)
    srv.listen(2)
    print("weather_proxy: listening on tcp/8080 -- Ctrl+C to stop",
          flush=True)
    # Pre-warm the cache so the board's single-shot GET is fast.
    try:
        fetch()
    except OSError as e:
        print(f"weather_proxy: upstream pre-warm failed: {e}", flush=True)
    while True:
        conn, addr = srv.accept()
        handle(conn, addr)
        print(f"weather_proxy: answered {addr[0]}", flush=True)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
