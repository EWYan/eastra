#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 compiler / linker flags.
#
# Included by the top-level CMakeLists.txt (before any target) once
# CONFIG_* is available.  The -march/-mabi values come from Kconfig
# (CONFIG_ARCH_RISCV64_MARCH / _MABI) so they are user-tunable via
# menuconfig; -mcmodel=medany is fixed for the RV64 M-mode port.
#
# These three flags are accepted by both GCC and Clang for RISC-V, so
# they are shared here.  Compiler-specific arch differences (e.g.
# -mno-relax, libgcc path resolution) live in
# arch/riscv64/compilers/<CMAKE_C_COMPILER_ID>.cmake.
#
# Flags are appended to EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS (defined by
# cmake/compiler.cmake) and to the eas_common_compile / eas_common_link
# interface targets, so every eas_library() and the kernel image pick
# them up uniformly without the top-level CMakeLists.txt needing any
# arch knowledge.

# march/mabi must appear on the link line too: the linker uses them to
# select the correct multilib variant of libgcc/compiler-rt (e.g. the
# soft-float lp64 libgcc that provides __floatsidf / __subdf3).
list(APPEND EAS_ARCH_CFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
)
list(APPEND EAS_ARCH_LDFLAGS
    -march=${CONFIG_ARCH_RISCV64_MARCH}
    -mabi=${CONFIG_ARCH_RISCV64_MABI}
    -mcmodel=medany
)

# Shared arch flags apply to all compilers; per-compiler arch flags
# (e.g. -mno-relax, libgcc path) extend them.
target_compile_options(eas_common_compile INTERFACE ${EAS_ARCH_CFLAGS})
target_link_options(eas_common_link INTERFACE ${EAS_ARCH_LDFLAGS})

# Dispatch to the compiler-specific arch flag file.
set(_eas_arch_compiler_file
    ${CMAKE_CURRENT_LIST_DIR}/compilers/${CMAKE_C_COMPILER_ID}.cmake)
if(NOT EXISTS ${_eas_arch_compiler_file})
    message(FATAL_ERROR
        "No arch compiler file for '${CMAKE_C_COMPILER_ID}'.\n"
        "Create arch/riscv64/compilers/${CMAKE_C_COMPILER_ID}.cmake "
        "(see GNU.cmake or Clang.cmake as a template).")
endif()
include(${_eas_arch_compiler_file})
