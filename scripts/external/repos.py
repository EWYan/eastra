#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Multi-repository management for the external content manifest
# (manifest.yaml): status over every checkout, clone for missing
# ones, pin verification and alignment.
#
# Usage:
#   repos.py <manifest.yaml> [status|fetch] [--only NAME]... [--force]
#
# status (default): one line per project --
#   <name>: ok <sha12>              checked out at the pinned commit
#   <name>: mismatch <head> != <rev>  differs from the pin
#   <name>: dirty                   has local edits (see below)
#   <name>: missing                 not cloned yet
#   A checkout that is both mismatched and dirty lists both; dirty
#   matters because fetch --force resets local edits.
#
# fetch: clone each missing checkout from its url, then verify the
#   pins.  With --force, mismatches are checked out at the pin
#   (detached HEAD; local edits are reset -- status first).
#
# --only NAME restricts either command to the named projects.
#
# The build locates the manifest through the EAS_MANIFEST
# environment variable (see cmake/external.cmake), not through
# anything this script writes.
#
# Exit code: 0 when every selected project is ok (and, for fetch,
# was made ok), 1 otherwise.
#

import os
import subprocess
import sys

try:
    import yaml
except ImportError:
    sys.stderr.write(
        "repos.py: PyYAML is required. Install with: pip install pyyaml\n")
    sys.exit(1)


def git(path, *args):
    return subprocess.run(["git", "-C", path, *args], check=False,
                          capture_output=True, text=True)


def main():
    argv = sys.argv[1:]
    force = "--force" in argv
    only = []
    while "--only" in argv:
        i = argv.index("--only")
        if i + 1 >= len(argv):
            sys.exit("repos.py: --only needs a project name")
        only.append(argv[i + 1])
        del argv[i:i + 2]
    args = [a for a in argv if not a.startswith("--")]
    if not 1 <= len(args) <= 2 or args[1] not in ("status", "fetch"):
        sys.exit("usage: repos.py <manifest.yaml> [status|fetch] "
                 "[--only NAME]... [--force]")
    manifest, command = args[0], args[1] if len(args) == 2 else "status"

    with open(manifest, encoding="utf-8") as f:
        data = yaml.safe_load(f) or {}
    root = os.path.dirname(os.path.abspath(manifest))

    projects = []
    for proj in data.get("projects") or []:
        for field in ("name", "url", "rev", "path"):
            if field not in proj:
                sys.exit(f"repos.py: project entry lacking '{field}': "
                         f"{proj}")
        if only and proj["name"] not in only:
            continue
        projects.append(proj)
    unknown = [n for n in only if n not in
               (p["name"] for p in data.get("projects") or [])]
    if unknown:
        sys.exit(f"repos.py: --only names not in the manifest: "
                 f"{', '.join(unknown)}")

    rc = 0
    for proj in projects:
        name = proj["name"]
        path = os.path.join(root, proj["path"])

        if not os.path.isdir(os.path.join(path, ".git")):
            if command == "fetch":
                print(f"repos: {name}: cloning {proj['url']}")
                if subprocess.run(["git", "clone", proj["url"], path],
                                  check=False).returncode:
                    print(f"repos: {name}: clone failed")
                    rc = 1
                    continue
            else:
                print(f"repos: {name}: missing")
                rc = 1
                continue

        head = git(path, "rev-parse", "HEAD").stdout.strip()
        want = git(path, "rev-parse",
                   f"{proj['rev']}^{{commit}}").stdout.strip()
        dirty = bool(git(path, "status", "--porcelain").stdout.strip())

        if not want:
            print(f"repos: {name}: bad rev '{proj['rev']}' "
                  f"(HEAD {head[:12]})")
            rc = 1
        elif head != want:
            if command == "fetch" and force:
                note = " (local edits reset)" if dirty else ""
                print(f"repos: {name}: HEAD {head[:12]} != {proj['rev']}: "
                      f"checking out the pin{note}")
                git(path, "checkout", "--detach", want)
            else:
                print(f"repos: {name}: mismatch {head[:12]} != "
                      f"{proj['rev']} ({want[:12]})"
                      + (" [dirty]" if dirty else ""))
                rc = 1
        elif dirty:
            print(f"repos: {name}: ok {head[:12]} [dirty]")
        else:
            print(f"repos: {name}: ok {head[:12]}")

    sys.exit(rc)


if __name__ == "__main__":
    main()
