#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Syscall shim for the toolchain-provided libc (newlib/picolibc):
# _write drains to the kernel console, _sbrk serves the libc
# allocator from a small private arena (the kernel's own heap is
# the TLSF one behind eas_malloc -- see eas/mm.h), the rest are
# link-stub failures.  Built only when CONFIG_LIBC_EXTERNAL; with
# the built-in libc this is an empty INTERFACE library.
eas_library(eas_libc_common
    SOURCES
        syscalls.c
    CONFIG LIBC_EXTERNAL
)
