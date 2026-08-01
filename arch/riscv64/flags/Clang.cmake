#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 arch flags for LLVM Clang.
#
# Included by arch/riscv64/arch.cmake when CMAKE_C_COMPILER_ID is Clang.
# Clang does not accept -mno-relax as a compile option; relaxation is
# disabled at link time via -mno-relax passed to lld.

# -mno-relax as a link flag only (Clang compile side does not accept it).
list(APPEND EAS_ARCH_LDFLAGS -mno-relax)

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
