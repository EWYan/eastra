#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(heap)
add_subdirectory(libc/eas libc/eas)
add_subdirectory(utils)

add_library(eas_lib INTERFACE)
target_link_libraries(eas_lib INTERFACE eas_heap eas_libc eas_utils)
