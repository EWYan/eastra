#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# CMake script style checker for eastra.
#
# Delegates to cmakelint (must be on PATH; install with
# 'pip install cmakelint').  The filters in LINT_FILTERS disable the
# checks that conflict with the project's conventions (4-space indent,
# 100-column limit handled explicitly), so only the rules that match
# the existing style are enforced.
#
# Usage:
#   scripts/cmakelint.py [<path>...]
#
# With no paths, checks every CMakeLists.txt and *.cmake file under the
# source tree (build artifacts are skipped).
#
# Exit code: 0 if all files are clean, 1 if any file has violations
# (or cmakelint is unavailable), 2 on usage error.

import argparse
import os
import shutil
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# cmakelint filters applied to every file.
#
# -whitespace/indent : cmakelint hard-codes a 2-space indent rule that
#                      cannot be reconfigured; the project uses 4-space
#                      indent, so this check would always misfire.
# -linelength        : supplied explicitly via --linelength=100 below.
LINT_FILTERS = [
    "-whitespace/indent",
    "-linelength",
]

# Directories that never contain first-party CMake scripts to check.
SKIP_DIRS = {
    "build", "build_host", ".git",
}


def iter_targets(paths):
    """Yield CMakeLists.txt / *.cmake files to check."""
    if paths:
        roots = paths
    else:
        roots = [REPO_ROOT]

    seen = set()
    for root in roots:
        root = os.path.abspath(root)
        if os.path.isfile(root):
            if _is_cmake_file(root) and root not in seen:
                seen.add(root)
                yield root
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
            for fn in filenames:
                if not _is_cmake_file(fn):
                    continue
                p = os.path.join(dirpath, fn)
                if p not in seen:
                    seen.add(p)
                    yield p


def _is_cmake_file(name):
    base = os.path.basename(name)
    return base == "CMakeLists.txt" or name.endswith(".cmake")


def main():
    ap = argparse.ArgumentParser(
        description="Check CMake script style via cmakelint.")
    ap.add_argument("paths", nargs="*",
                    help="files/dirs to check (default: whole source tree)")
    args = ap.parse_args()

    lint = shutil.which("cmakelint")
    if not lint:
        sys.stderr.write(
            "error: cmakelint not found on PATH.\n"
            "  Install with: pip install cmakelint\n")
        return 1

    targets = list(iter_targets(args.paths))
    if not targets:
        sys.stderr.write("warning: no CMake files found to check\n")
        return 0

    # Run cmakelint once with all targets + filters; it reports per-file.
    # Filters are a single comma-separated list passed to --filter.
    cmd = [lint, "--linelength=100",
           "--filter=" + ",".join(LINT_FILTERS)]
    cmd.extend(targets)
    result = subprocess.run(cmd, cwd=REPO_ROOT, capture_output=True, text=True)

    # cmakelint prints a per-file header only for files with violations;
    # surface everything it wrote, then summarise.
    out = result.stdout.strip()
    if out:
        sys.stdout.write(out + "\n")

    checked = len(targets)
    if result.returncode != 0:
        sys.stderr.write(
            f"\ncmake-lint: {checked} file(s) checked, some have "
            f"violations.\n")
        return 1

    print(f"cmake-lint: {checked} file(s) checked, all clean.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
