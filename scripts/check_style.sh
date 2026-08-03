#!/bin/sh
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Unified style-check entry point for eastra.
#
# Runs both the C/C++ checker (scripts/checkpatch.py, via clang-format)
# and the CMake checker (scripts/cmakelint.py, via cmakelint) and
# reports a combined result.
#
# Usage:
#   scripts/check_style.sh [--fix-c] [<path>...]
#
# --fix-c : let checkpatch.py rewrite C/C++ files in place (clang-format
#           -i).  CMake checking is always report-only.
#
# Exit code: 0 if everything is clean, 1 otherwise.

set -u

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

c_args=""
cmake_args=""
case "${1:-}" in
    --fix-c) c_args="--fix"; shift ;;
esac

rc=0

# shellcheck disable=SC2086
python3 "$SCRIPT_DIR/checkpatch.py" $c_args "$@" || rc=1
python3 "$SCRIPT_DIR/cmakelint.py" "$@" || rc=1

exit $rc
