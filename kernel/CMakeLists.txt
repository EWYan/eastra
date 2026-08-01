#
# Copyright (c) 2026 eastra contributors
#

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
