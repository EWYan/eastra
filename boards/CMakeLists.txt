#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(${BOARD})

list(APPEND EAS_KERNEL_LIBS eas_board)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
