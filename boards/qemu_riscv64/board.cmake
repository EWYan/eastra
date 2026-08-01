#
# Copyright (c) 2026 eastra contributors
#
# Per-board CMake fragment, included by the top-level CMakeLists.txt
# before Kconfig runs.  Declares board-level properties:
#
#   EAS_BOARD_ARCH        architecture directory (e.g. riscv64),
#                         used for add_subdirectory, include paths,
#                         and exported as the ARCH env var for kconfiglib
#
#   EAS_BOARD_TOOLCHAIN   architecture prefix for toolchain files under
#                         cmake/toolchains/ (e.g. riscv64 ->
#                         riscv64-gcc.cmake by default).  Override the
#                         compiler with -DEAS_TOOLCHAIN=clang to select
#                         riscv64-clang.cmake, or pass
#                         -DCMAKE_TOOLCHAIN_FILE=... explicitly.
#

set(EAS_BOARD_ARCH        riscv64)
set(EAS_BOARD_TOOLCHAIN   riscv64)
