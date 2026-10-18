#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

eas_library(eas_shell
    SOURCES
        shell.c
    CONFIG SHELL
    DEPENDS eas_console
    # WHOLE_ARCHIVE: shell.c carries the SYSTEM-level EAS_SYS_INIT
    # entry (the boards no longer call eas_shell_init by hand, so
    # nothing anchors the object) and the "help" shell command,
    # both registered through linker sections / unreferenced
    # symbols.
    WHOLE_ARCHIVE
)
