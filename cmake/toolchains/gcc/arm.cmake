#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Cross-compilation toolchain file for bare-metal ARMv7-M targets
# using the Arm GNU Toolchain (arm-none-eabi-).  Selected
# automatically when BOARD is set and the board's ARCH is arm.
#
# A bare-metal toolchain is required: the distro arm-linux-gnueabihf
# compiler cannot link Cortex-M images (its libgcc objects carry
# A-profile build attributes and conflict with M-profile code, and
# its glibc headers pull a stubs-soft.h that does not ship).

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)

# Prefer a toolchain on PATH, falling back to the standard install
# location used on this host (same pattern as the QEMU lookup).
find_program(EAS_ARM_NONE_EABI_GCC arm-none-eabi-gcc
    HINTS /opt/arm-gnu-13.2/bin /opt/gcc-arm-none-eabi/bin
)
if(NOT EAS_ARM_NONE_EABI_GCC)
    message(FATAL_ERROR
        "arm-none-eabi-gcc not found.  Install the Arm GNU Toolchain, e.g.\n"
        "  wget -O /tmp/arm-gnu-toolchain.tar.xz https://armkeil.blob.core.windows.net/developer/Files/downloads/gnu/13.2.rel1/binrel/arm-gnu-toolchain-13.2.rel1-x86_64-arm-none-eabi.tar.xz\n"
        "  sudo tar -xJf /tmp/arm-gnu-toolchain.tar.xz -C /opt/\n"
        "  sudo mv /opt/arm-gnu-toolchain-13.2.rel1-x86_64-arm-none-eabi /opt/arm-gnu-13.2")
endif()

get_filename_component(EAS_ARM_TOOLCHAIN_DIR ${EAS_ARM_NONE_EABI_GCC} DIRECTORY)
set(CROSS_COMPILE ${EAS_ARM_TOOLCHAIN_DIR}/arm-none-eabi- CACHE STRING "Cross toolchain prefix")

# Windows hosts: find_program() locates arm-none-eabi-gcc.exe, but the
# CROSS_COMPILE prefix construction below strips the suffix; restore it
# so CMake's exists() check on the compiler path passes.
set(EAS_TOOLCHAIN_EXE_SUFFIX "")
if(CMAKE_HOST_WIN32)
    set(EAS_TOOLCHAIN_EXE_SUFFIX ".exe")
endif()

set(CMAKE_C_COMPILER   ${CROSS_COMPILE}gcc${EAS_TOOLCHAIN_EXE_SUFFIX})
set(CMAKE_ASM_COMPILER ${CROSS_COMPILE}gcc${EAS_TOOLCHAIN_EXE_SUFFIX})
set(CMAKE_OBJCOPY      ${CROSS_COMPILE}objcopy${EAS_TOOLCHAIN_EXE_SUFFIX})
set(CMAKE_OBJDUMP      ${CROSS_COMPILE}objdump${EAS_TOOLCHAIN_EXE_SUFFIX})
set(CMAKE_NM           ${CROSS_COMPILE}nm${EAS_TOOLCHAIN_EXE_SUFFIX})

# Freestanding target: static linking only.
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

# -mfloat-abi=soft: the kernel never touches the FPU, so no s16-s31
# context and exception frames stay basic.  libgcc's Cortex-M multilib
# provides the __aeabi_ helpers (e.g. 64-bit division) with M-profile
# attributes.
#
# The CPU model comes from Kconfig (CONFIG_ARM_MCPU, declared in
# arch/arm/Kconfig; SoC Kconfig.defconfigs set the part-specific
# value, e.g. cortex-m33 for the nRF5340 application core), the same
# way the RISC-V file takes -march/-mabi.  The value must appear on
# the link line too: the linker selects the multilib variant of
# libgcc from it (gcc 13.2 ships the thumb/v8-m.main/nofp variant an
# -mcpu=cortex-m33 build resolves to).
#
# -fno-asynchronous-unwind-tables: bare-metal gcc still emits allocatable
# .ARM.exidx by default; as an unmapped section it would be placed by the
# linker on top of the stack/heap area carved out of RAM.
list(APPEND EAS_ARCH_CFLAGS
    -mcpu=${CONFIG_ARM_MCPU}
    -mthumb
    -mfloat-abi=soft
    -fno-asynchronous-unwind-tables
)
list(APPEND EAS_ARCH_LDFLAGS
    -mcpu=${CONFIG_ARM_MCPU}
    -mthumb
    -mfloat-abi=soft
    -Wl,--build-id=none
    # printk's software float formatting pulls prebuilt libgcc helpers
    # (e.g. _arm_fixunsdfsi.o) whose objects predate .note.GNU-stack;
    # ld then implies an executable stack and warns (and will change
    # the default outright in future binutils).  Nothing loads this
    # image through an OS, so declare the stack non-executable.
    -Wl,-z,noexecstack
)
