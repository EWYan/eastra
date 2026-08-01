# Copyright (c) 2026 eastra contributors
#
# Host-side test suite for eastra.
#
# Usage:
#   mkdir -p build && cd build
#   cmake ..
#   make
#   ctest --output-on-failure
#
# Or run a single test binary directly, e.g.:
#   ./test_ringbuf

cmake_minimum_required(VERSION 3.13)
project(eastra_tests C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Repository root (one level above test/)
set(EAS_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)

add_compile_options(-Wall -Wextra -Werror -g -O0)

include_directories(
    ${EAS_ROOT}/include
    ${EAS_ROOT}/lib/libc/eas/include
    ${EAS_ROOT}/kernel
)

enable_testing()

# --- test_string ------------------------------------------------------------
add_executable(test_string
    ${CMAKE_CURRENT_SOURCE_DIR}/test_string.c
    ${EAS_ROOT}/lib/libc/eas/source/string/mem.c
    ${EAS_ROOT}/lib/libc/eas/source/string/str.c
)
add_test(NAME test_string COMMAND test_string)

# --- test_heap --------------------------------------------------------------
add_executable(test_heap
    ${CMAKE_CURRENT_SOURCE_DIR}/test_heap.c
    ${EAS_ROOT}/lib/heap/heap_init.c
    ${EAS_ROOT}/lib/heap/heap_malloc.c
    ${EAS_ROOT}/lib/heap/heap_free.c
    ${EAS_ROOT}/lib/heap/heap_extra.c
    ${EAS_ROOT}/lib/heap/heap_info.c
)
add_test(NAME test_heap COMMAND test_heap)

# --- test_ringbuf -----------------------------------------------------------
add_executable(test_ringbuf
    ${CMAKE_CURRENT_SOURCE_DIR}/test_ringbuf.c
    ${EAS_ROOT}/lib/utils/ringbuf.c
)
add_test(NAME test_ringbuf COMMAND test_ringbuf)

# --- test_mlist -------------------------------------------------------------
add_executable(test_mlist ${CMAKE_CURRENT_SOURCE_DIR}/test_mlist.c)
add_test(NAME test_mlist COMMAND test_mlist)

# --- test_dlist -------------------------------------------------------------
add_executable(test_dlist ${CMAKE_CURRENT_SOURCE_DIR}/test_dlist.c)
add_test(NAME test_dlist COMMAND test_dlist)

# --- test_slist -------------------------------------------------------------
add_executable(test_slist ${CMAKE_CURRENT_SOURCE_DIR}/test_slist.c)
add_test(NAME test_slist COMMAND test_slist)

# --- test_thread ------------------------------------------------------------
add_executable(test_thread
    ${CMAKE_CURRENT_SOURCE_DIR}/test_thread.c
    ${EAS_ROOT}/kernel/thread.c
    ${EAS_ROOT}/kernel/sched.c
    ${EAS_ROOT}/kernel/clock.c
    ${EAS_ROOT}/kernel/timer.c
    ${EAS_ROOT}/kernel/init.c
    ${EAS_ROOT}/kernel/irq.c
    ${EAS_ROOT}/test/host/arch_stub.c
    ${EAS_ROOT}/kernel/sem.c
    ${EAS_ROOT}/lib/heap/heap_init.c
    ${EAS_ROOT}/lib/heap/heap_malloc.c
    ${EAS_ROOT}/lib/heap/heap_free.c
    ${EAS_ROOT}/lib/heap/heap_extra.c
    ${EAS_ROOT}/lib/heap/heap_info.c
)
add_test(NAME test_thread COMMAND test_thread)

# --- test_sem ---------------------------------------------------------------
add_executable(test_sem
    ${CMAKE_CURRENT_SOURCE_DIR}/test_sem.c
    ${EAS_ROOT}/kernel/thread.c
    ${EAS_ROOT}/kernel/sched.c
    ${EAS_ROOT}/kernel/clock.c
    ${EAS_ROOT}/kernel/timer.c
    ${EAS_ROOT}/kernel/init.c
    ${EAS_ROOT}/kernel/irq.c
    ${EAS_ROOT}/test/host/arch_stub.c
    ${EAS_ROOT}/kernel/sem.c
    ${EAS_ROOT}/lib/heap/heap_init.c
    ${EAS_ROOT}/lib/heap/heap_malloc.c
    ${EAS_ROOT}/lib/heap/heap_free.c
    ${EAS_ROOT}/lib/heap/heap_extra.c
    ${EAS_ROOT}/lib/heap/heap_info.c
)
add_test(NAME test_sem COMMAND test_sem)

# --- test_mutex -------------------------------------------------------------
add_executable(test_mutex
    ${CMAKE_CURRENT_SOURCE_DIR}/test_mutex.c
    ${EAS_ROOT}/kernel/thread.c
    ${EAS_ROOT}/kernel/sched.c
    ${EAS_ROOT}/kernel/clock.c
    ${EAS_ROOT}/kernel/timer.c
    ${EAS_ROOT}/kernel/init.c
    ${EAS_ROOT}/kernel/irq.c
    ${EAS_ROOT}/test/host/arch_stub.c
    ${EAS_ROOT}/kernel/sem.c
    ${EAS_ROOT}/kernel/mutex.c
    ${EAS_ROOT}/lib/heap/heap_init.c
    ${EAS_ROOT}/lib/heap/heap_malloc.c
    ${EAS_ROOT}/lib/heap/heap_free.c
    ${EAS_ROOT}/lib/heap/heap_extra.c
    ${EAS_ROOT}/lib/heap/heap_info.c
)
add_test(NAME test_mutex COMMAND test_mutex)

# --- test_event -------------------------------------------------------------
add_executable(test_event
    ${CMAKE_CURRENT_SOURCE_DIR}/test_event.c
    ${EAS_ROOT}/kernel/thread.c
    ${EAS_ROOT}/kernel/sched.c
    ${EAS_ROOT}/kernel/clock.c
    ${EAS_ROOT}/kernel/timer.c
    ${EAS_ROOT}/kernel/init.c
    ${EAS_ROOT}/kernel/irq.c
    ${EAS_ROOT}/test/host/arch_stub.c
    ${EAS_ROOT}/kernel/sem.c
    ${EAS_ROOT}/kernel/mutex.c
    ${EAS_ROOT}/kernel/event.c
    ${EAS_ROOT}/lib/heap/heap_init.c
    ${EAS_ROOT}/lib/heap/heap_malloc.c
    ${EAS_ROOT}/lib/heap/heap_free.c
    ${EAS_ROOT}/lib/heap/heap_extra.c
    ${EAS_ROOT}/lib/heap/heap_info.c
)
add_test(NAME test_event COMMAND test_event)
