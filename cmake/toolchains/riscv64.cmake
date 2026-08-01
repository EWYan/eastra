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
