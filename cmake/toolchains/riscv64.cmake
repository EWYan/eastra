#
# Copyright (c) 2026 eastra contributors
#
# Cross-compilation toolchain file for bare-metal targets.
# Selected automatically when BOARD is set.
#

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR riscv64)

set(CROSS_COMPILE riscv64-unknown-elf- CACHE STRING "Cross toolchain prefix")

set(CMAKE_C_COMPILER   ${CROSS_COMPILE}gcc)
set(CMAKE_ASM_COMPILER ${CROSS_COMPILE}gcc)
set(CMAKE_OBJCOPY      ${CROSS_COMPILE}objcopy)
set(CMAKE_OBJDUMP      ${CROSS_COMPILE}objdump)

# Freestanding target: no host programs to run, static linking only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# CMAKE_SYSTEM_NAME=Generic has no platform module, so the
# WHOLE_ARCHIVE and RESCAN link features used by $<LINK_LIBRARY> and
# $<LINK_GROUP> generator expressions are not set up by default.
# Define them here (same as Platform/Linux.cmake).
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE
    "LINKER:--whole-archive"
    "<LINK_ITEM>"
    "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)

set(CMAKE_LINK_GROUP_USING_RESCAN
    "LINKER:--start-group"
    "LINKER:--end-group")
set(CMAKE_LINK_GROUP_USING_RESCAN_SUPPORTED TRUE)
