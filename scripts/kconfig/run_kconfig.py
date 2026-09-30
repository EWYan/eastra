#!/usr/bin/env python3
#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Kconfig driver script for the eastra build.
#
# Runs kconfiglib against the root Kconfig and produces three outputs:
#
#   .config                        full configuration
#   include/generated/autoconf.h   CONFIG_* macros for the compiler
#   eas_kconfig.cmake              CONFIG_* as CMake variables
#
# Usage:
#   run_kconfig.py <srctree> <board> <arch> <soc> <kconfig> <dotconfig-in>
#                  <dotconfig-out> <autoconf.h> <eas_kconfig.cmake>
#                  [fragment ...] [-- app ...]
#
# <srctree>       root of the source tree (where Kconfig lives)
# <board>         board name (e.g. qemu/riscv64)
# <arch>          arch directory name (e.g. riscv)
# <soc>           SoC directory name (e.g. qemu_virt_riscv); may be empty
#                 for host-side builds that have no board/SoC
# <kconfig>       path to the root Kconfig
# <dotconfig-in>  seed .config (may be empty / non-existent on first run)
# <dotconfig-out> output .config path
# <autoconf.h>    output autoconf.h path
# <eas_kconfig.cmake>  output CMake variables file path
# <fragment>      optional .config fragments (e.g. an app's prj.conf),
#                 merged over the seed in the order given -- later
#                 fragments win.  A fragment is a partial .config: only
#                 the symbols it mentions are assigned, everything else
#                 keeps the value it already had.
# <app>           optional app directories (after "--"), each with a
#                 Kconfig defining the symbols its prj.conf sets; the
#                 Kconfig is osource'd into the tree so an app carries
#                 its own symbols and nothing upstream has to know it
#                 exists.

import os
import sys
import tempfile

try:
    import kconfiglib
except ImportError:
    sys.stderr.write(
        "error: kconfiglib not found. Install with: pip install kconfiglib\n")
    sys.exit(1)


def main():
    argv = sys.argv[1:]
    (srctree, board, arch, soc,
     kconfig_path, dotconfig_in,
     config_out, header_path, cmake_path) = argv[:9]

    rest = argv[9:]
    if "--" in rest:
        sep = rest.index("--")
        fragments = rest[:sep]
        app_dirs = rest[sep + 1:]
    else:
        fragments = rest
        app_dirs = []

    # Environment variables consumed by kconfiglib:
    #   srctree        -- root for relative source paths in Kconfig
    #   BOARD/ARCH/SOC -- expanded by the root Kconfig's osource lines
    #   KCONFIG_CONFIG -- where kconfiglib reads/writes .config
    os.environ["srctree"] = srctree
    os.environ.setdefault("KCONFIG_CONFIG", config_out)
    if board:
        os.environ.setdefault("BOARD", board)
    if arch:
        os.environ.setdefault("ARCH", arch)
    if soc:
        os.environ.setdefault("SOC", soc)

    os.makedirs(os.path.dirname(header_path), exist_ok=True)
    os.makedirs(os.path.dirname(cmake_path), exist_ok=True)

    # The tree is the root Kconfig plus the Kconfig of every app
    # directory: an app carries its own symbols, so nothing upstream
    # has to know it exists.  A wrapper Kconfig osources both (osource
    # tolerates an app dir without a Kconfig).  Paths go in with
    # forward slashes: backslashes in Kconfig strings are escape
    # sequences (C:\repos loses its \r long before any filesystem is
    # consulted).
    def kpath(p):
        return os.path.abspath(p).replace("\\", "/")

    wrapper_lines = [f'osource "{kpath(kconfig_path)}"\n']
    for app_dir in app_dirs:
        if os.path.isdir(app_dir):
            wrapper_lines.append(f'osource "{kpath(app_dir)}/Kconfig"\n')
    wrapper_fd, wrapper_path = tempfile.mkstemp(suffix=".Kconfig",
                                                text=True)
    try:
        with os.fdopen(wrapper_fd, "w") as f:
            f.writelines(wrapper_lines)
        kconf = kconfiglib.Kconfig(wrapper_path, warn_to_stderr=False)
    finally:
        try:
            os.remove(wrapper_path)
        except OSError:
            # Windows: AV scanners and the search indexer routinely
            # hold a fresh temp file open for a moment, and failing
            # the whole configure over a leaked %TEMP% file is far
            # worse than the leak itself.
            pass

    if dotconfig_in and os.path.exists(dotconfig_in):
        kconf.load_config(dotconfig_in)

    # App config fragments merge on top of the seed (the board
    # defconfig or the build tree's .config): each assigns only the
    # symbols it mentions, later fragments winning over earlier ones.
    for fragment in fragments:
        kconf.load_config(fragment, replace=False)

    # kconfiglib rewrites .config / autoconf.h unconditionally, which
    # would make ninja think the build is dirty on every run.  Write
    # through a temp file and only replace the destination when the
    # content actually changed.  save_old=False on write_config
    # suppresses the <path>.old backup that kconfiglib would otherwise
    # leave next to the temp file (and thus leak into the build tree).
    _write_via_temp(
        lambda p: kconf.write_config(p, save_old=False), config_out)
    _write_via_temp(kconf.write_autoconf, header_path)

    # Export the configuration as CMake variables.
    lines = ["# Generated by kconfiglib -- do not edit\n"]
    for name, sym in kconf.syms.items():
        val = sym.str_value
        if sym.orig_type == kconfiglib.BOOL:
            if val == "y":
                lines.append(f"set(CONFIG_{name} y)\n")
        elif sym.orig_type == kconfiglib.INT:
            lines.append(f"set(CONFIG_{name} {val})\n")
        elif sym.orig_type == kconfiglib.STRING:
            lines.append(f'set(CONFIG_{name} "{val}")\n')
    _write_text_if_changed(cmake_path, "".join(lines))


def _write_via_temp(write_fn, path):
    """Write via a temp file; only replace the destination on change."""
    fd, tmp = tempfile.mkstemp(dir=os.path.dirname(path) or ".")
    os.close(fd)
    try:
        write_fn(tmp)
        with open(tmp) as f:
            new = f.read()
        try:
            with open(path) as f:
                old = f.read()
        except OSError:
            old = None
        if new != old:
            os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.remove(tmp)


def _write_text_if_changed(path, text):
    """Write text to path only if the content differs."""
    try:
        with open(path) as f:
            if f.read() == text:
                return
    except OSError:
        pass
    with open(path, "w") as f:
        f.write(text)


if __name__ == "__main__":
    main()
