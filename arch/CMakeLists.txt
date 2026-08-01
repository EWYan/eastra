#
# Copyright (c) 2026 eastra contributors
#

# arch.cmake for the selected arch is included by the top-level
# CMakeLists.txt (before any add_subdirectory) so that arch-specific
# compile/link flags are in place for every target.
add_subdirectory(${CONFIG_ARCH})
