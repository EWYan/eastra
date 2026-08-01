#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_kernel
    SOURCES
        init.c
        sched.c
        thread.c
        clock.c
        irq.c
        sem.c
        mutex.c
        event.c
        timer.c
)

if(CONFIG_EAS_MALLOC_DEFAULT_HEAP)
    target_sources(eas_kernel PRIVATE mm.c)
endif()

list(APPEND EAS_KERNEL_LIBS eas_kernel)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
