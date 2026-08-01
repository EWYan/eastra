#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(${CONFIG_ARCH})

list(APPEND EAS_KERNEL_LIBS eas_arch)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
