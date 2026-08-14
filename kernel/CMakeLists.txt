#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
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
        msgq.c
)
target_include_directories(eas_kernel PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(CONFIG_MALLOC_DEFAULT_HEAP)
    target_sources(eas_kernel PRIVATE mm.c)
endif()
