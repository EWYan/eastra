#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Cross-compilation toolchain file for bare-metal RISC-V targets
# using GNU GCC.  Selected automatically when BOARD is set (the
# top-level CMakeLists.txt combines EAS_TOOLCHAIN=gcc with the board's
# ARCH to resolve cmake/toolchains/gcc/riscv.cmake).
#
# This file is loaded by project() -- possibly multiple times during
# compiler detection -- so it must not create targets (add_library/
# target_*).  Arch flags that depend on CONFIG_* (available because
# Kconfig runs before project()) are accumulated in EAS_ARCH_CFLAGS /
# EAS_ARCH_LDFLAGS here; cmake/flags.cmake applies them to the
# eas_compile_flags / eas_link_flags INTERFACE targets later.
#
# -march/-mabi come from Kconfig (user-tunable via menuconfig);
# -mcmodel=medany is fixed for the M-mode port.
# -mno-relax is GCC-specific (accepted as both a compile and link flag,
# unlike Clang).  GCC's own libgcc is found automatically by its driver.
# The cross-compiler prefix (riscv32 / riscv64) is derived from XLEN.

set(CMAKE_SYSTEM_NAME Generic)

# Derive the QEMU/system-processor bits from XLEN: riscv32 / riscv64.
if(CONFIG_ARCH_RISCV_XLEN_32)
    set(_riscv_bits 32)
else()
    set(_riscv_bits 64)
endif()
set(CMAKE_SYSTEM_PROCESSOR riscv${_riscv_bits})

# Select the cross-compiler prefix.  Some distros ship a dedicated
# riscv32-unknown-elf-gcc for RV32; others rely on the riscv64
# multilib toolchain (a single driver that builds both RV32 and RV64
# via -march/-mabi).  Prefer the width-matching prefix, then the
# multilib riscv64 prefix, then the unified riscv-none-elf- prefix
# (xPack / SiFive embedded distributions).  The embedded builds
# configure libgcc with --with-cmodel=medany, which matters for
# RV64 kernels linked above 2 GiB (e.g. QEMU virt DRAM at
# 0x80000000): distro libgcc defaults to medlow, whose absolute
# R_RISCV_HI20 relocations cannot reach that high and fail to link.
find_program(_riscv_native_gcc riscv${_riscv_bits}-unknown-elf-gcc)
if(_riscv_native_gcc)
    set(CROSS_COMPILE riscv${_riscv_bits}-unknown-elf- CACHE STRING "Cross toolchain prefix")
else()
    find_program(_riscv64_multilib_gcc riscv64-unknown-elf-gcc)
    if(_riscv64_multilib_gcc)
        set(CROSS_COMPILE riscv64-unknown-elf- CACHE STRING "Cross toolchain prefix")
    else()
        find_program(_riscv_none_elf_gcc riscv-none-elf-gcc)
        if(_riscv_none_elf_gcc)
            set(CROSS_COMPILE riscv-none-elf- CACHE STRING "Cross toolchain prefix")
        else()
            message(FATAL_ERROR
                "No RISC-V cross compiler found: expected riscv${_riscv_bits}-unknown-elf-gcc, "
                "riscv64-unknown-elf-gcc or riscv-none-elf-gcc on PATH.")
        endif()
    endif()
endif()

set(CMAKE_C_COMPILER   ${CROSS_COMPILE}gcc)
set(CMAKE_ASM_COMPILER ${CROSS_COMPILE}gcc)
set(CMAKE_OBJCOPY      ${CROSS_COMPILE}objcopy)
set(CMAKE_OBJDUMP      ${CROSS_COMPILE}objdump)
set(CMAKE_NM           ${CROSS_COMPILE}nm)

# Freestanding target: no host programs to run, static linking only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

# CMAKE_SYSTEM_NAME=Generic has no platform module, so the WHOLE_ARCHIVE
# link feature used by the $<LINK_LIBRARY:WHOLE_ARCHIVE,...> generator
# expression is not set up by default.  Define it here (same as
# Platform/Linux.cmake) so that test/target's linker-section registrations
# are not garbage-collected out of the kernel image.
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE
    "LINKER:--whole-archive"
    "<LINK_ITEM>"
    "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)

# ---- Arch flags (RISC-V) ---------------------------------------------
# march/mabi must appear on the link line too: the linker uses them to
# select the correct multilib variant of libgcc (e.g. the soft-float
# lp64/ilp32 libgcc that provides __floatsidf / __subdf3).
list(APPEND EAS_ARCH_CFLAGS
    -march=${CONFIG_ARCH_RISCV_MARCH}
    -mabi=${CONFIG_ARCH_RISCV_MABI}
    -mcmodel=medany
    -mno-relax
)
list(APPEND EAS_ARCH_LDFLAGS
    -march=${CONFIG_ARCH_RISCV_MARCH}
    -mabi=${CONFIG_ARCH_RISCV_MABI}
    -mcmodel=medany
    -mno-relax
)
