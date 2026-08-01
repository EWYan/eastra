#
# Copyright (c) 2026 eastra contributors
#
# LLVM Clang compile / link flags.
#
# Included by cmake/toolchains/flags.cmake when EAS_TOOLCHAIN is clang.
# Clang accepts most GCC flag spellings (-ffreestanding, -Os, -Wall,
# -ffunction-sections, ...), so the shared set is nearly identical;
# differences are noted inline.  Appends to the eas_common_compile /
# eas_common_link INTERFACE targets created by flags.cmake.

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

# Clang's compiler-rt does not ship RISC-V bare-metal builtins in this
# distro, so soft-float helper routines (__floatsidf / __subdf3 ...) are
# taken from GCC's libgcc instead.  Resolve the multilib-specific libgcc
# directory via the matching GCC cross-compiler (which shares the same
# -march/-mabi) and add it to the link line.
#
# The GCC prefix is always riscv64-unknown-elf- because the bare-metal
# GCC toolchain is multilib: a single driver serves both RV32 and RV64
# (selected by -march/-mabi), so the libgcc multilib always matches.
find_program(EAS_RISCV_GCC riscv64-unknown-elf-gcc REQUIRED)
execute_process(
    COMMAND ${EAS_RISCV_GCC}
            -march=${CONFIG_ARCH_RISCV_MARCH}
            -mabi=${CONFIG_ARCH_RISCV_MABI}
            -print-libgcc-file-name
    OUTPUT_VARIABLE _libgcc_path
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
get_filename_component(_libgcc_dir "${_libgcc_path}" DIRECTORY)
target_link_options(eas_common_link INTERFACE -L${_libgcc_dir})
