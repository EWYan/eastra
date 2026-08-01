#
# Copyright (c) 2026 eastra contributors
#
# Cross-compilation toolchain file for bare-metal RISC-V64 targets
# using GNU GCC.  Selected automatically when BOARD is set (the
# top-level CMakeLists.txt combines EAS_TOOLCHAIN=gcc with the board's
# EAS_BOARD_ARCH to resolve cmake/toolchains/gcc/riscv64.cmake).
#

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv64)

set(CROSS_COMPILE riscv64-unknown-elf- CACHE STRING "Cross toolchain prefix")

set(CMAKE_C_COMPILER   ${CROSS_COMPILE}gcc)
set(CMAKE_ASM_COMPILER ${CROSS_COMPILE}gcc)
set(CMAKE_OBJCOPY      ${CROSS_COMPILE}objcopy)
set(CMAKE_OBJDUMP      ${CROSS_COMPILE}objdump)
set(CMAKE_NM           ${CROSS_COMPILE}nm)

# Freestanding target: no host programs to run, static linking only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# CMAKE_SYSTEM_NAME=Generic has no platform module, so the WHOLE_ARCHIVE
# link feature used by the $<LINK_LIBRARY:WHOLE_ARCHIVE,...> generator
# expression is not set up by default.  Define it here (same as
# Platform/Linux.cmake) so that test/target's linker-section registrations
# are not garbage-collected out of the kernel image.
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE
    "LINKER:--whole-archive"
    "<LINK_ITEM>"
    "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)
