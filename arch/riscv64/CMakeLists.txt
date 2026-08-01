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
    CONFIGS
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
        ARCH_RISCV64
)
