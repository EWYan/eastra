#
# Copyright (c) 2026 eastra contributors
#
# Architecture-independent compiler / linker flags.
#
# Included once from the top-level CMakeLists.txt, after Kconfig has
# populated the CONFIG_* variables and before any targets are created.
# Architecture-specific flags (march/mabi/-mcmodel/...) are NOT set
# here -- they live in arch/<arch>/arch.cmake so that adding a new
# architecture only touches that arch's directory.
#
# Two interface targets carry the flags to consumers:
#
#   eas_common_compile  -- compile options + the CONFIG_EAS_KCONFIG
#                          definition, applied to every eas_library()
#                          via the eas_includes link below.
#   eas_common_link     -- link options shared by every executable
#                          (currently just the kernel image).
#
# The arch/<arch>/arch.cmake fragment appends arch-specific flags to
# these same targets (or to EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS, see
# below), so the split stays clean.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# CMAKE_EXPORT_COMPILE_COMMANDS must be set before targets are created.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Compile options (freestanding C, size-optimised, strict) ----------
add_library(eas_common_compile INTERFACE)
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
target_compile_definitions(eas_common_compile INTERFACE CONFIG_EAS_KCONFIG)

# ---- Link options (bare-metal, section GC, map file) -------------------
#
# The linker-script and -Map path are filled in by the top-level
# CMakeLists.txt via EAS_LINKER_SCRIPT / the build dir; the generic
# flags that every link needs live here.
set(EAS_LINK_FLAGS
    -nostdlib
    -static
    -Wl,--gc-sections
)
add_library(eas_common_link INTERFACE)
target_link_options(eas_common_link INTERFACE ${EAS_LINK_FLAGS})

# Arch fragments append to these so the final link (kernel.elf) can
# pick up arch-specific link flags in one place.  They start empty and
# are populated by arch/<arch>/arch.cmake.
set(EAS_ARCH_CFLAGS "")
set(EAS_ARCH_LDFLAGS "")
