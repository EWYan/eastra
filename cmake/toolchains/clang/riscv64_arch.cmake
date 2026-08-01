#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 arch flags for LLVM Clang.
#
# Included by cmake/flags.cmake after Kconfig has populated CONFIG_*
# (so -march/-mabi are available) and after the Clang common flags.
#
# -march/-mabi/-mcmodel are shared with the GCC port but live here
# per-compiler for self-containment.  Clang does not accept -mno-relax
# as a compile option; relaxation is disabled at link time via
# -mno-relax passed to lld.
#
# Clang's compiler-rt does not ship RISC-V bare-metal builtins in this
# distro, so soft-float helper routines (__floatsidf / __subdf3 ...) are
# taken from GCC's libgcc instead.  Resolve the multilib-specific libgcc
# directory via the matching GCC cross-compiler (which shares the same
# -march/-mabi) and add it to the link line.

list(APPEND EAS_ARCH_CFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
)
list(APPEND EAS_ARCH_LDFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
    -mno-relax
)

target_compile_options(eas_common_compile INTERFACE ${EAS_ARCH_CFLAGS})
target_link_options(eas_common_link INTERFACE ${EAS_ARCH_LDFLAGS})

# Clang's compiler-rt does not ship RISC-V bare-metal builtins in this
# distro, so soft-float helper routines (__floatsidf / __subdf3 ...) are
# taken from GCC's libgcc instead.  Resolve the multilib-specific libgcc
# directory via the matching GCC cross-compiler (which shares the same
# -march/-mabi) and add it to the link line.
find_program(EAS_RISCV64_GCC riscv64-unknown-elf-gcc REQUIRED)
execute_process(
    COMMAND ${EAS_RISCV64_GCC}
            -march=${CONFIG_ARCH_RISCV64_MARCH}
            -mabi=${CONFIG_ARCH_RISCV64_MABI}
            -print-libgcc-file-name
    OUTPUT_VARIABLE _libgcc_path
    OUTPUT_STRIP_TRAILING_WHITESPACE
)
get_filename_component(_libgcc_dir "${_libgcc_path}" DIRECTORY)
target_link_options(eas_common_link INTERFACE -L${_libgcc_dir})
