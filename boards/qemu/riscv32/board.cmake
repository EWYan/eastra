#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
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
#   SOC                   SoC directory (e.g. qemu_virt_riscv), exported
#                         as the SOC env var so the root Kconfig can
#                         osource "soc/$(SOC)/Kconfig".  A board selects
#                         exactly one SoC; the SoC provides peripheral
#                         base addresses via Kconfig.defconfig.
#

set(ARCH                  riscv)
set(SOC                   qemu_virt_riscv)
