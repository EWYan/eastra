#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# The pre-project pipeline, shared verbatim by the two build
# entries:
#
#   * the platform's own top-level CMakeLists.txt (standalone)
#   * product entry stubs in external content roots
#
# Both run this file, then call project(<name> C ASM) -- the
# language-enabling project() must be the literal, direct call in
# the top-level CMakeLists (CMake fabricates a phantom project()
# otherwise), and it must come after this file because the FIRST
# project() call is what loads CMAKE_TOOLCHAIN_FILE, whose arch
# flags read the CONFIG_* variables Kconfig produces here.
#
# Expects EAS_ROOT and (see the guard) BOARD; EAS_EXTERNAL_ROOT,
# EAS_MANIFEST and MODULES may already be set by the entry.  Leaves
# behind ARCH, CMAKE_TOOLCHAIN_FILE, the EAS_EXT_* manifest
# locations, the resolved EAS_MODULES / EAS_MODULE_CONF, and every
# CONFIG_*.
#

if(NOT BOARD)
    message(FATAL_ERROR
        "No board selected. Configure with -DBOARD=<board>, e.g.\n"
        "  cmake -B build/qemu/riscv64 -DBOARD=qemu/riscv64\n"
        "For host-side unit tests use test/host instead:\n"
        "  cmake -B build_host -S test/host")
endif()

# Load the board fragment before project(): it declares ARCH, which
# determines the cross toolchain; ARCH is also exported as an
# environment variable for kconfiglib's $(ARCH) expansion (see
# cmake/kconfig.cmake).
set(EAS_BOARD_CMAKE ${EAS_ROOT}/boards/${BOARD}/board.cmake)
if(NOT EXISTS ${EAS_BOARD_CMAKE})
    message(FATAL_ERROR
        "boards/${BOARD}/board.cmake is missing.\n"
        "Every board must declare its architecture.")
endif()
include(${EAS_BOARD_CMAKE})

# Select the toolchain: prefer an explicit -DCMAKE_TOOLCHAIN_FILE from
# the user; otherwise derive it from the compiler (EAS_TOOLCHAIN, gcc
# by default) and the board's architecture (ARCH), giving a file
# path of cmake/toolchains/<compiler>/<arch>.cmake.
#   cmake -DBOARD=qemu/riscv64                       # gcc/riscv.cmake
#   cmake -DBOARD=qemu/riscv64 -DEAS_TOOLCHAIN=clang # clang/riscv.cmake
if(NOT EAS_TOOLCHAIN)
    set(EAS_TOOLCHAIN gcc)
endif()
if(NOT CMAKE_TOOLCHAIN_FILE AND ARCH)
    set(CMAKE_TOOLCHAIN_FILE
        ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/${ARCH}.cmake)
endif()

# External content first: -DEAS_EXTERNAL_ROOT / EAS_MANIFEST adds
# the manifest's third-party locations (EAS_EXT_*) and its module
# entries to MODULES, so both consumers below see them.
include(external)

# Resolve -DMODULES (plus the external module entries) before
# Kconfig: both the kconfig step (the .config fragments) and the
# add_subdirectory loop later on (the module entries) consume what
# cmake/modules.cmake produces.
include(modules)

# Run Kconfig before project() so CONFIG_* is available when the
# toolchain file is loaded by project() -- this lets arch flags that
# depend on CONFIG_ARCH_RISCV_MARCH/_MABI live in the toolchain file
# itself rather than a separate post-Kconfig fragment.
include(kconfig)   # sets CONFIG_* (uses ARCH env var)
