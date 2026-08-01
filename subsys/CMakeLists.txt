#
# Copyright (c) 2026 eastra contributors
#

add_subdirectory(console)
add_subdirectory(shell)

add_library(eas_subsys INTERFACE)
target_link_libraries(eas_subsys INTERFACE eas_console eas_shell)
