#
# Copyright (c) 2026 eastra contributors
#
# Per-board CMake fragment, included by the top-level CMakeLists.txt
# before Kconfig runs.  Declares board-level properties:
#
#   EAS_BOARD_ARCH        architecture directory (e.g. riscv64),
#                         used for add_subdirectory, include paths,
#                         exported as the ARCH env var for kconfiglib,
#                         and combined with EAS_TOOLCHAIN to select the
#                         toolchain file cmake/toolchains/<tc>/<arch>.cmake
#

set(EAS_BOARD_ARCH        riscv64)
