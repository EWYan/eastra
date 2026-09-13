#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Unified style-check entry point for eastra.
#
# Runs both the C/C++ checker (scripts/checkpatch.py, via
# clang-format) and the CMake checker (scripts/cmakelint.py, via
# cmakelint) and reports a combined result.
#
# Usage:
#   scripts/check_style.py [--fix-c] [<path>...]
#
# --fix-c : let checkpatch.py rewrite C/C++ files in place
#           (clang-format -i).  CMake checking is always report-only.
#
# Exit code: 0 if everything is clean, 1 otherwise.
#
# Pure Python, and the sub-checkers run with the same interpreter,
# so the entry point works on any host -- no POSIX shell required.

import os
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))


def main():
    args = sys.argv[1:]

    c_args = []
    if args and args[0] == "--fix-c":
        c_args.append("--fix")
        args = args[1:]

    rc = 0
    for script, extra in (("checkpatch.py", c_args), ("cmakelint.py", [])):
        cmd = [sys.executable, os.path.join(SCRIPT_DIR, script)]
        cmd += extra + args
        result = subprocess.run(cmd)
        if result.returncode != 0:
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
