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
target_include_directories(eas_kernel PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${EAS_ROOT}/arch/${ARCH}/include
)

if(CONFIG_MALLOC_DEFAULT_HEAP)
    target_sources(eas_kernel PRIVATE mm.c)
endif()
