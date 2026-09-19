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
#   scripts/check_style.py [--fix-c] [--diff [<rev>]] [<path>...]
#
# Options:
#   --fix-c          Let checkpatch.py rewrite C/C++ files in place
#                    (clang-format -i).  CMake checking is always
#                    report-only.
#
#   --diff [<rev>]   Check only the files of one changeset instead
#                    of the whole tree.  The file list comes from
#                    git; deleted files drop out, and each sub-
#                    checker still filters by extension (.c/.h for
#                    checkpatch.py, CMakeLists.txt/*.cmake for
#                    cmakelint.py), so non-code files in the list
#                    are simply not checked.
#
#                    <rev> is resolved through git rev-parse and may
#                    be anything git names: a hash, HEAD, HEAD~2, a
#                    branch or tag name, or a range A..B.  A token
#                    that is not a rev is treated as an ordinary
#                    path argument instead.
#
#   <path>...        Explicit files or directories, checked as-is
#                    (combined with the --diff list when both are
#                    given).  Without --diff and without paths, the
#                    whole source tree is checked.
#
# Behaviors:
#   scripts/check_style.py                     full tree, report only
#   scripts/check_style.py --fix-c             full tree, fix C files
#   scripts/check_style.py --diff              uncommitted changes:
#                                              working-tree diffs
#                                              against HEAD plus
#                                              untracked files
#   scripts/check_style.py --diff <commit>     that commit's own
#                                              changed files
#   scripts/check_style.py --diff A..B         everything the range
#                                              touches (e.g.
#                                              HEAD~3..HEAD for the
#                                              last three commits)
#   scripts/check_style.py --fix-c --diff      fix the uncommitted
#                                              files in place
#   scripts/check_style.py <path>...           just those paths
#
# Exit code: 0 if everything is clean, 1 otherwise (2 or another
# code if a sub-checker fails to run).
#
# Pure Python, and the sub-checkers run with the same interpreter,
# so the entry point works on any host -- no POSIX shell required.

import os
import subprocess
import sys

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))


def git_files(rev):
    """Files of one changeset as absolute paths.

    rev is None for the uncommitted work (working-tree changes plus
    untracked files), a single commit-ish for that commit's own
    changes, or a range (A..B).  Deleted files drop out; surviving
    paths are de-duplicated.
    """
    if rev is None:
        cmds = [["git", "diff", "--name-only", "HEAD"],
                ["git", "ls-files", "--others", "--exclude-standard"]]
    elif ".." in rev:
        cmds = [["git", "diff", "--name-only", rev]]
    else:
        cmds = [["git", "diff-tree", "--no-commit-id", "--name-only",
                 "-r", "--root", rev]]

    out = []
    for cmd in cmds:
        result = subprocess.run(cmd, capture_output=True, text=True)
        if result.returncode != 0:
            sys.stderr.write(f"error: {' '.join(cmd)} failed:\n"
                             f"{result.stderr}")
            sys.exit(1)
        for f in result.stdout.splitlines():
            if not f.strip():
                continue
            path = os.path.abspath(f)
            if os.path.isfile(path) and path not in out:
                out.append(path)
    return out


def is_revish(token):
    """True when git resolves @p token as a rev or a rev range."""
    parts = [p for p in token.split("..") if p]
    if len(parts) > 1:
        args = [[p + "^{commit}"] for p in parts]
    else:
        args = [[token + "^{commit}"]]

    for a in args:
        check = subprocess.run(["git", "rev-parse", "--verify", "--quiet"] + a,
                               capture_output=True)
        if check.returncode != 0:
            return False
    return True


def main():
    args = sys.argv[1:]

    fix = False
    rev = None
    diff = False
    paths = []

    i = 0
    while i < len(args):
        arg = args[i]
        if arg == "--fix-c":
            fix = True
        elif arg == "--diff":
            diff = True
            # An immediately following token is the rev (or range)
            # when git resolves it; otherwise --diff means the working
            # tree and the token is an ordinary path.
            nxt = args[i + 1] if i + 1 < len(args) else None
            if nxt is not None and not nxt.startswith("--") and is_revish(nxt):
                rev = nxt
                i += 1
        else:
            paths.append(arg)
        i += 1

    if diff:
        files = git_files(rev)
        what = rev if rev is not None else "uncommitted changes"
        if not files:
            print(f"style: no checkable files in {what}.", flush=True)
            return 0
        print(f"style: checking {len(files)} file(s) from {what}:", flush=True)
        for f in files:
            print(f"  {os.path.relpath(f)}", flush=True)
        paths = files + paths

    c_args = ["--fix"] if fix else []

    rc = 0
    for script, extra in (("checkpatch.py", c_args), ("cmakelint.py", [])):
        cmd = [sys.executable, os.path.join(SCRIPT_DIR, script)]
        cmd += extra + paths
        result = subprocess.run(cmd)
        if result.returncode != 0:
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
