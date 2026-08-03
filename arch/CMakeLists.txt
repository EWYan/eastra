#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Arch-specific compile/link flags are set by cmake/flags.cmake
# (dispatching to cmake/toolchains/<toolchain>/<arch>_arch.cmake)
# before any add_subdirectory, so they are in place for every target.
add_subdirectory(${ARCH})
