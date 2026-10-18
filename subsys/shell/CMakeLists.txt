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

# Command history (up/down arrow recall): keep the storage file out
# of the build entirely when the feature is off.
if(CONFIG_SHELL_HISTORY)
    target_sources(eas_shell PRIVATE history.c)
endif()
