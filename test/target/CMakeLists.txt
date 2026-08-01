#
# Copyright (c) 2026 eastra contributors
#

# Target-side tests register shell commands via a linker section, so
# the library is linked with --whole-archive (WHOLE_ARCHIVE below) to
# keep those sections from being garbage-collected out of the image.

eas_library(eas_test_target
    SOURCES
        test_thread.c
        test_sem.c
        test_mm.c
        test_sched.c
        test_mutex.c
        test_event.c
    CONFIG TEST
    DEPENDS eas_shell
    WHOLE_ARCHIVE
)
target_include_directories(eas_test_target PRIVATE ${EAS_ROOT}/kernel/include)
