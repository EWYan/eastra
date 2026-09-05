#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Cross-compilation toolchain file for bare-metal AArch64 targets
# using GNU GCC (aarch64-linux-gnu-).  Selected automatically when
# BOARD is set and the board's ARCH is arm64.
#
# Loaded by project() -- must not create targets.  Arch flags are
# fixed for the port: ARMv8-A, general-purpose registers only (the
# kernel never touches FP/SIMD, so no FPU state save/restore).

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CROSS_COMPILE aarch64-linux-gnu- CACHE STRING "Cross toolchain prefix")

set(CMAKE_C_COMPILER   ${CROSS_COMPILE}gcc)
set(CMAKE_ASM_COMPILER ${CROSS_COMPILE}gcc)
set(CMAKE_OBJCOPY      ${CROSS_COMPILE}objcopy)
set(CMAKE_OBJDUMP      ${CROSS_COMPILE}objdump)
set(CMAKE_NM           ${CROSS_COMPILE}nm)

# Freestanding target: static linking only.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)

set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE
    "LINKER:--whole-archive"
    "<LINK_ITEM>"
    "LINKER:--no-whole-archive")
set(CMAKE_LINK_LIBRARY_USING_WHOLE_ARCHIVE_SUPPORTED TRUE)

# No -mgeneral-regs-only: printk.c implements %f with double
# arithmetic (thread context only; ISRs never touch FP state).
#
# -fno-pie / -no-pie: distro cross-gcc defaults to PIE, which directs
# address-taken symbol accesses through the GOT and would need a
# dynamically-relocated image; the bare-metal link is static.
# -fno-asynchronous-unwind-tables: aarch64 gcc emits allocatable
# .eh_frame by default; as an unmapped section it would be placed by
# the linker on top of the boot/ISR stack area carved out of RAM.
list(APPEND EAS_ARCH_CFLAGS
    -march=armv8-a
    -fno-pie
    -fno-asynchronous-unwind-tables
)
list(APPEND EAS_ARCH_LDFLAGS
    -no-pie
    # Distro ld emits a .note.gnu.build-id by default; the note lands
    # as an orphan section ahead of .text.boot and mangles the
    # program headers (two overlapping LOAD segments at RAM base).
    -Wl,--build-id=none
)

