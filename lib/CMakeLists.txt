#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(heap)
add_subdirectory(libc/eas libc/eas)
add_subdirectory(utils)

list(APPEND EAS_KERNEL_LIBS eas_heap eas_libc eas_utils)
set(EAS_KERNEL_LIBS ${EAS_KERNEL_LIBS} PARENT_SCOPE)
