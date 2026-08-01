#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(console)
add_subdirectory(shell)

list(APPEND EAS_KERNEL_LIBS eas_console eas_shell)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
