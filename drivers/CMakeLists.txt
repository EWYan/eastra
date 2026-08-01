#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(serial)

add_library(eas_drivers INTERFACE)
target_link_libraries(eas_drivers INTERFACE eas_serial)
