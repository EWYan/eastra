#
# Copyright (c) 2026 eastra contributors
#

# Arch-specific compile/link flags are set by cmake/toolchains/flags.cmake
# (dispatching to cmake/toolchains/<toolchain>/<arch>_arch.cmake)
# before any add_subdirectory, so they are in place for every target.
add_subdirectory(${CONFIG_ARCH})
