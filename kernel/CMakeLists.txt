#
# Copyright (c) 2026 eastra contributors
#

# NOTE: arch_stub.c is intentionally NOT part of the target kernel.
# It provides weak host-side stubs for the arch_* API so that the
# host unit tests can link without a real architecture port.  On the
# target the real implementations come from arch/<arch>/.  Shipping it
# in the target static library would let its weak arch_syscall_start /
# arch_syscall_yield win over the strong ones in arch/riscv64/syscall.c
# (static-library member extraction), silently disabling context
# switching.

eas_library(eas_kernel
    SOURCES
        init.c
        mm.c
        sched.c
        thread.c
        clock.c
        irq.c
        sem.c
        mutex.c
        event.c
        timer.c
    CONFIGS
        -
        EAS_MALLOC_DEFAULT_HEAP
        -
        -
        -
        -
        -
        -
        -
        -
)
