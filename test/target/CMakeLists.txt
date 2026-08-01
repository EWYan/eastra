#
# Copyright (c) 2026 eastra contributors
#

# Target-side tests register shell commands via a linker section, so
# they are linked with --whole-archive from the kernel image (see
# $<LINK_LIBRARY:WHOLE_ARCHIVE,...> in the top-level CMakeLists.txt).

eas_library(eas_test_target
    SOURCES
        test_thread.c
        test_sem.c
        test_mm.c
        test_sched.c
        test_mutex.c
        test_event.c
    CONFIG EAS_TEST
    DEPENDS eas_shell
)
