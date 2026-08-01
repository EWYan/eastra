#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(serial)

list(APPEND EAS_KERNEL_LIBS eas_serial)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
