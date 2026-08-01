#
# Copyright (c) 2026 eastra contributors
#

# Target-side tests run on the real board and register themselves as
# shell commands (test_thread, test_sem, ...) via EAS_SHELL_CMD_ADD
# records in a dedicated linker section.  They must be linked with
# --whole-archive so the linker does not drop the otherwise-unreferenced
# command objects.

eas_library(eas_test_target
    SOURCES
        test_thread.c
        test_sem.c
        test_mm.c
        test_sched.c
        test_mutex.c
        test_event.c
    CONFIGS
        EAS_TEST
        EAS_TEST
        EAS_TEST
        EAS_TEST
        EAS_TEST
        EAS_TEST
    DEPENDS
        eas_shell
    WHOLE_ARCHIVE
)
