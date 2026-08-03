#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# GNU GCC compile / link flags.
#
# Included by cmake/flags.cmake when EAS_TOOLCHAIN is gcc.
# Appends GCC-specific options to the eas_compile_flags /
# eas_link_flags INTERFACE targets created by flags.cmake.

target_compile_options(eas_compile_flags INTERFACE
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

target_link_options(eas_link_flags INTERFACE
    -nostdlib
    -static
    -Wl,--gc-sections
    -T ${EAS_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_BINARY_DIR}/${EAS_IMAGE}.map
)
