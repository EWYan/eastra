#
# Copyright (c) 2026 eastra contributors
#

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
    WHOLE_ARCHIVE
)
