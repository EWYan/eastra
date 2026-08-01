#
# Copyright (c) 2026 eastra contributors
#
# Per-board CMake fragment, included by the top-level CMakeLists.txt
# before Kconfig runs.  Declares the architecture directory this board
# maps to, so that ARCH can be exported as an environment variable for
# kconfiglib (which expands $(ARCH) in source paths at parse time).
#

set(EAS_BOARD_ARCH riscv64)
