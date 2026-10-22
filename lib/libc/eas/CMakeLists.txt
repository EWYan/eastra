#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Only the built-in libc is compiled when EAS_LIBC_EAS is selected.
# When EAS_LIBC_EXTERNAL is chosen instead, eas_library() emits an
# empty INTERFACE library so references to eas_libc still resolve, and
# the toolchain-provided libc is expected to supply string/mem etc.
eas_library(eas_libc
    SOURCES
        source/string/str.c
        source/stdlib/stdlib.c
    CONFIG LIBC_EAS
)

# Architecture-optimized mem* implementations replace the generic C
# versions in mem.c when CONFIG_LIBC_ARCH_MEMOPS is enabled; the
# arch layer is then expected to provide memset/memcpy/memmove/
# memcmp/memchr (e.g. from arch/<arch>/libc/).  When disabled (the
# default) the portable word-width-optimized C versions are used.
if(CONFIG_LIBC_EAS AND NOT CONFIG_LIBC_ARCH_MEMOPS)
    target_sources(eas_libc PRIVATE source/string/mem.c)
endif()
