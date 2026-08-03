#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Cross-compilation toolchain file for bare-metal RISC-V targets
# using LLVM/Clang + lld.
#
# Select with -DEAS_TOOLCHAIN=clang (or pass
# -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/clang/riscv.cmake).
#
# This file is loaded by project() -- possibly multiple times during
# compiler detection -- so it must not create targets (add_library/
# target_*).  Arch flags that depend on CONFIG_* (available because
# Kconfig runs before project()) are accumulated in EAS_ARCH_CFLAGS /
# EAS_ARCH_LDFLAGS here; cmake/flags.cmake applies them to the
# eas_compile_flags / eas_link_flags INTERFACE targets later.
#
# Clang has no built-in notion of a target prefix like GCC's
# riscv64-unknown-elf-, so the target triple and linker are specified
# explicitly here.  Clang's own compiler-rt does not ship RISC-V
# bare-metal builtins in this distro, so soft-float helper routines
# (__floatsidf / __subdf3 ...) are taken from GCC's libgcc instead --
# the path is resolved in cmake/toolchains/clang/common.cmake (after
# Kconfig has fixed -march/-mabi) and passed on the link line.
#
# -march/-mabi come from Kconfig; -mcmodel=medany is fixed for the
# M-mode port.  Clang does not accept -mno-relax as a compile option;
# relaxation is disabled at link time via -mno-relax passed to lld.
# The LLVM target triple (riscv32/riscv64) is derived from XLEN.

set(CMAKE_SYSTEM_NAME Generic)

# Derive the LLVM target triple from XLEN: riscv32- or riscv64-.
if(CONFIG_ARCH_RISCV_XLEN_32)
    set(_riscv_bits 32)
else()
    set(_riscv_bits 64)
endif()
set(CMAKE_SYSTEM_PROCESSOR riscv${_riscv_bits})

set(EAS_LLVM_TARGET riscv${_riscv_bits}-unknown-elf)

# The distro ships versioned binaries (clang-18, ld.lld-18, ...); no
# unversioned symlinks exist, so search for the versioned names.
find_program(CMAKE_C_COMPILER   clang-18 REQUIRED)
find_program(CMAKE_ASM_COMPILER clang-18 REQUIRED)

# Clang needs an explicit --target for cross-compilation; CMake passes
# CMAKE_C_COMPILER_TARGET to every compiler invocation.
set(CMAKE_C_COMPILER_TARGET   ${EAS_LLVM_TARGET})
set(CMAKE_ASM_COMPILER_TARGET ${EAS_LLVM_TARGET})

# Use lld (LLVM's linker) instead of the system ld.
set(CMAKE_LINKER_TYPE LLD CACHE STRING "Linker" FORCE)

find_program(CMAKE_OBJCOPY llvm-objcopy-18 REQUIRED)
find_program(CMAKE_OBJDUMP llvm-objdump-18 REQUIRED)
find_program(CMAKE_NM      llvm-nm-18      REQUIRED)

# Freestanding target: no host programs to run, static linking only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# CMAKE_SYSTEM_NAME=Generic has no platform module, so the WHOLE_ARCHIVE
# link feature used by the $<LINK_LIBRARY:WHOLE_ARCHIVE,...> generator
# expression is not set up by default.  lld accepts the GNU ld syntax
# (--whole-archive / --no-whole-archive), so reuse the same definition.
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE
    "LINKER:--whole-archive"
    "<LINK_ITEM>"
    "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)

# ---- Arch flags (RISC-V) ---------------------------------------------
list(APPEND EAS_ARCH_CFLAGS
    -march=${CONFIG_ARCH_RISCV_MARCH}
    -mabi=${CONFIG_ARCH_RISCV_MABI}
    -mcmodel=medany
)
list(APPEND EAS_ARCH_LDFLAGS
    -march=${CONFIG_ARCH_RISCV_MARCH}
    -mabi=${CONFIG_ARCH_RISCV_MABI}
    -mcmodel=medany
    -mno-relax
)
