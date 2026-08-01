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
# Compiler dispatch
# -----------------
# Flags that differ between GCC and Clang are expressed with
# generator expressions keyed on CMAKE_C_COMPILER_ID, so adding a
# compiler (or a flag that diverges) is a local change here.  Flags
# that are spelt identically by both compilers are listed once as
# plain options.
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
#
# The flags below are accepted verbatim by both GCC and Clang, so no
# per-compiler dispatch is needed.  If a future flag diverges, wrap it
# in $<COMPILE_LANG_AND_ID:C,GNU> / $<COMPILE_LANG_AND_ID:C,Clang>.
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

# ---- Link options (bare-metal, section GC) ----------------------------
#
# -nostdlib/-static are understood by both gcc and clang drivers.
# --gc-sections is accepted by both ld.bfd (GCC's default) and lld
# (Clang's default for bare-metal), so it is shared.  The linker
# script path and -Map output are added per-target by the top-level
# CMakeLists.txt (EAS_LINK_FLAGS), as they depend on files defined
# there.
add_library(eas_common_link INTERFACE)
target_link_options(eas_common_link INTERFACE
    -nostdlib
    -static
    -Wl,--gc-sections
)

# Arch fragments append to these so the final link (eastra.elf) can
# pick up arch-specific link flags in one place.  They start empty and
# are populated by arch/<arch>/arch.cmake.
set(EAS_ARCH_CFLAGS "")
set(EAS_ARCH_LDFLAGS "")
