#
# Copyright (c) 2026 eastra contributors
#
# RISC-V64 compiler / linker flags.
#
# Included by the top-level CMakeLists.txt (before any target) once
# CONFIG_* is available.  The -march/-mabi values come from Kconfig
# (CONFIG_ARCH_RISCV64_MARCH / _MABI) so they are user-tunable via
# menuconfig; -mcmodel=medany and -mno-relax are fixed for the RV64
# M-mode port.
#
# Compiler dispatch: -march/-mabi/-mcmodel=medany are accepted by both
# GCC and Clang for RISC-V.  -mno-relax is GCC syntax; Clang's RISC-V
# backend honours linker relaxation via -Wl,-mno-relax at link time
# rather than as a compile flag, so it is split with generator
# expressions.  If more flags diverge, add $<COMPILE_LANG_AND_ID:C,..>
# branches here.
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

target_compile_options(eas_common_compile INTERFACE
    ${EAS_ARCH_CFLAGS}
    # -mno-relax: GCC compile flag.  Clang does not implement it as a
    # compile option; relaxation is disabled at link time below.
    $<$<COMPILE_LANG_AND_ID:C,GNU>:-mno-relax>
)
target_link_options(eas_common_link INTERFACE
    ${EAS_ARCH_LDFLAGS}
    # -mno-relax disables linker relaxation.  ld.bfd (GCC) and lld
    # (Clang) both accept it; dispatch on the link language's compiler
    # id so only the matching branch is emitted.
    $<$<LINK_LANG_AND_ID:C,GNU>:-mno-relax>
    $<$<LINK_LANG_AND_ID:C,Clang>:-mno-relax>
)

# Clang's compiler-rt does not ship RISC-V bare-metal builtins in this
# distro, so soft-float helper routines (__floatsidf / __subdf3 ...) are
# taken from GCC's libgcc instead.  Resolve the multilib-specific libgcc
# directory via the matching GCC cross-compiler (which shares the same
# -march/-mabi) and add it to the link line.  GCC's own libgcc is found
# automatically by its driver, so this only runs for Clang.
if(CMAKE_C_COMPILER_ID STREQUAL "Clang")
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
    target_link_options(eas_common_link INTERFACE
        -L${_libgcc_dir}
    )
endif()
