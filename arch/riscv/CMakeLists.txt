#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_arch
    SOURCES
        head.S
        trap_vector.S
        trap.c
        clint.c
        plic.c
        thread.c
        irq.c
        syscall.c
        cpu_idle.c
        timer.c
    CONFIG ARCH_RISCV
)
target_include_directories(eas_arch PRIVATE ${EAS_ROOT}/kernel/include)
