#
# Copyright (c) 2026 eastra contributors
#
# GNU GCC compile / link flags.
#
# Included by cmake/toolchain_flags.cmake when EAS_TOOLCHAIN is gcc.
# Appends GCC-specific options to the eas_common_compile /
# eas_common_link INTERFACE targets created by toolchain_flags.cmake.

target_compile_options(eas_common_compile INTERFACE
    -ffreestanding
    -fno-common
    -ffunction-sections
    -fdata-sections
    -fno-omit-frame-pointer
    -Os
    -g
    -Wall
    -Wextra
    -Werror
)

target_link_options(eas_common_link INTERFACE
    -nostdlib
    -static
    -Wl,--gc-sections
)
