#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(target)

add_library(eas_test INTERFACE)
target_link_libraries(eas_test INTERFACE eas_test_target)
