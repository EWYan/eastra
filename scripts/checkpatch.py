#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# C/C++ source style checker for eastra.
#
# Delegates to clang-format (must be on PATH) using the repo's
# .clang-format, and reports any file whose formatting differs.  The
# .clang-format config encodes the project's Linux-derived style
# (4-space indent, 100-column limit, switch/case aligned, etc.).
#
# Usage:
#   scripts/checkpatch.py [--fix] [<path>...]
#
# With no paths, checks every tracked .c/.h file under the source tree
# (build artifacts and third-party files are skipped).  --fix rewrites
# files in place instead of just reporting.
#
# Exit code: 0 if all files are clean, 1 if any file needs formatting
# (or clang-format is unavailable), 2 on usage error.

import argparse
import os
import shutil
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Directories that never contain first-party sources to check.
SKIP_DIRS = {
    "build", "build_host", ".git",
}


def find_clang_format():
    for name in ("clang-format", "clang-format-18", "clang-format-17",
                 "clang-format-16", "clang-format-15"):
        path = shutil.which(name)
        if path:
            return path
    return None


def iter_targets(paths):
    """Yield .c/.h files to check, honouring SKIP_DIRS."""
    if paths:
        roots = paths
    else:
        roots = [REPO_ROOT]

    seen = set()
    for root in roots:
        root = os.path.abspath(root)
        if os.path.isfile(root):
            if root.endswith((".c", ".h")) and root not in seen:
                seen.add(root)
                yield root
            continue
        for dirpath, dirnames, filenames in os.walk(root):
            # Prune build/output dirs in-place.
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
            for fn in filenames:
                if not fn.endswith((".c", ".h")):
                    continue
                p = os.path.join(dirpath, fn)
                if p not in seen:
                    seen.add(p)
                    yield p


def check_file(cf, path, fix):
    """Return True if path is clean (or became clean after fix)."""
    if fix:
        result = subprocess.run(
            [cf, "-i", "--style=file", path],
            cwd=REPO_ROOT, capture_output=True, text=True)
        if result.returncode != 0:
            sys.stderr.write(f"clang-format failed on {path}:\n"
                             f"{result.stderr}")
            return False
        return True

    # Dry-run: clang-format prints the reformatted file to stdout when
    # it differs; --dry-run with --Werror makes it exit non-zero in
    # that case, and we capture the diff via stderr.
    result = subprocess.run(
        [cf, "--dry-run", "--Werror", "--style=file", path],
        cwd=REPO_ROOT, capture_output=True, text=True)
    if result.returncode == 0:
        return True
    sys.stderr.write(f"style: {os.path.relpath(path, REPO_ROOT)} "
                     f"needs formatting\n")
    # clang-format prints a short diagnostic to stderr; surface it.
    if result.stderr.strip():
        sys.stderr.write(result.stderr)
    return False


def main():
    ap = argparse.ArgumentParser(
        description="Check C/C++ style via clang-format (Linux style).")
    ap.add_argument("--fix", action="store_true",
                    help="rewrite files in place instead of just reporting")
    ap.add_argument("paths", nargs="*",
                    help="files/dirs to check (default: whole source tree)")
    args = ap.parse_args()

    cf = find_clang_format()
    if not cf:
        sys.stderr.write(
            "error: clang-format not found on PATH.\n"
            "  Install it (e.g. 'apt install clang-format') and retry.\n")
        return 1

    dirty = False
    checked = 0
    for path in iter_targets(args.paths):
        checked += 1
        if not check_file(cf, path, args.fix):
            dirty = True

    if checked == 0:
        sys.stderr.write("warning: no .c/.h files found to check\n")

    if dirty:
        sys.stderr.write(
            f"\n{checked} file(s) checked, some need formatting.\n"
            "  Fix with: scripts/checkpatch.py --fix\n")
        return 1

    print(f"style: {checked} file(s) checked, all clean.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
