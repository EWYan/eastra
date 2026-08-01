#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_arch
    SOURCES
        trap_vector.S
        trap.c
        clint.c
        plic.c
        thread.c
        irq.c
        syscall.c
        cpu_idle.c
    CONFIG ARCH_RISCV
)
target_include_directories(eas_arch PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${EAS_ROOT}/kernel/include
)
