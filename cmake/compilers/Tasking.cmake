#
# Copyright (c) 2026 eastra contributors
#
# TASKING compile / link flags (placeholder).
#
# Included by cmake/compiler.cmake when CMAKE_C_COMPILER_ID is Tasking.
# The TASKING toolchain uses -- prefix syntax and different flag names
# for many common concepts; fill in the equivalents below when adding
# real TASKING support.
#
# Reference (TASKING TriCore v6.3):
#   -ffunction-sections  ->  --sections=function
#   -fdata-sections      ->  --sections=data
#   -Os                  ->  --tradeoff=4 (size-biased)
#   -Wall                ->  --warnings (no direct equivalent)
#   -Werror              ->  --warnings_are_errors
#   -nostdlib            ->  --no-default-lib
#   -Wl,--gc-sections    ->  --remove-unused-sections
#   -ffreestanding       ->  (implicit for bare-metal targets)

target_compile_options(eas_common_compile INTERFACE
    # TODO: translate to TASKING flag syntax when a toolchain is available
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
