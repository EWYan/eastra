#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# LLVM Clang compile / link flags.
#
# Included by cmake/flags.cmake when EAS_TOOLCHAIN is clang.
# Clang accepts most GCC flag spellings (-ffreestanding, -Os, -Wall,
# -ffunction-sections, ...), so the shared set is nearly identical;
# differences are noted inline.  Appends to the eas_compile_flags /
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

# LIBC_EXTERNAL: -nostartfiles keeps the kernel's own entry and
# linker script while the clang driver (through the GCC-compatible
# linker, with the cross sysroot) links the toolchain libc.  The
# built-in libc stays -nostdlib.
if(CONFIG_LIBC_EXTERNAL)
    target_link_options(eas_link_flags INTERFACE -nostartfiles)
else()
    target_link_options(eas_link_flags INTERFACE -nostdlib)
endif()
target_link_options(eas_link_flags INTERFACE
    -static
    -Wl,--gc-sections
    -T ${EAS_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_BINARY_DIR}/${EAS_IMAGE}.map
)

# Clang's compiler-rt does not ship RISC-V bare-metal builtins in this
# distro, so soft-float helper routines (__floatsidf / __subdf3 ...) are
# taken from GCC's libgcc instead.  Resolve the multilib-specific libgcc
# directory via the matching GCC cross-compiler (which shares the same
# -march/-mabi) and add it to the link line.
#
# Prefer the width-matching GCC prefix (riscv32/riscv64); fall back to
# the multilib riscv64-unknown-elf-gcc if the dedicated one is absent.
if(CONFIG_ARCH_RISCV_XLEN_32)
    find_program(EAS_RISCV_GCC riscv32-unknown-elf-gcc)
endif()
if(NOT EAS_RISCV_GCC)
    find_program(EAS_RISCV_GCC riscv64-unknown-elf-gcc REQUIRED)
endif()
execute_process(
    COMMAND ${EAS_RISCV_GCC}
            -march=${CONFIG_ARCH_RISCV_MARCH}
            -mabi=${CONFIG_ARCH_RISCV_MABI}
            -print-libgcc-file-name
    OUTPUT_VARIABLE _libgcc_path
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
get_filename_component(_libgcc_dir "${_libgcc_path}" DIRECTORY)
target_link_options(eas_link_flags INTERFACE -L${_libgcc_dir})
