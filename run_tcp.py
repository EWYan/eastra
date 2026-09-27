#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Start the host-side TCP peers for the "test_tcp" shell command
# (replacement for the former run_tcp.sh; works on Linux, Windows
# and macOS hosts).
#
# Simply runs scripts/test_net_helper.py, which:
#
#   1. Listens as a TCP server on :8888  (eastra connects as client)
#   2. Connects as a client to :9999     (eastra listens as server,
#      reached via QEMU hostfwd tcp::9999-:9999)
#   3. Echoes UDP datagrams on :7777     (for "test_udp" et al)
#
# Usage:
#
#   python3 run_tcp.py &
#   python3 run_board.py --rv64
#   $ test_tcp
#
# Exit code: the helper's exit code (Ctrl+C stops it).

import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent
HELPER = REPO_ROOT / "scripts" / "test_net_helper.py"


def main():
    if not HELPER.is_file():
        sys.exit(f"run_tcp.py: helper not found: {HELPER}")
    sys.exit(subprocess.run([sys.executable, str(HELPER)]).returncode)


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
