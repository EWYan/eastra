#
# Copyright (c) 2026 eastra contributors
#
# Per-board CMake fragment, included by the top-level CMakeLists.txt
# before Kconfig runs.  Declares board-level properties:
#
#   ARCH                  architecture directory (e.g. riscv),
#                         used for add_subdirectory, include paths,
#                         exported as the ARCH env var for kconfiglib,
#                         and combined with EAS_TOOLCHAIN to select the
#                         toolchain file cmake/toolchains/<tc>/<arch>.cmake
#

set(ARCH                  riscv)
