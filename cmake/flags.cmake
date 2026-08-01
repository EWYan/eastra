#
# Copyright (c) 2026 eastra contributors
#
# Compiler / linker flag framework.
#
# Included once from the top-level CMakeLists.txt, after project() has
# identified the compiler (CMAKE_C_COMPILER_ID) and after Kconfig has
# populated CONFIG_*.  Creates two INTERFACE targets that carry flags
# to every eas_library() and the kernel image:
#
#   eas_common_compile  -- compile options + CONFIG_KCONFIG define
#   eas_common_link     -- link options
#
# Compiler-specific flags live in cmake/toolchains/<toolchain>/common.cmake
# and are included here by EAS_TOOLCHAIN (gcc, clang, ...).
# This keeps each compiler's spelling in its own directory; adding a new
# compiler only requires adding one directory under cmake/toolchains/.
#
# Architecture-specific flags (march/mabi/-mcmodel/...) live alongside
# the common flags, in cmake/toolchains/<toolchain>/<arch>_arch.cmake,
# and are included right after the common flags below.  This co-locates
# all compiler+arch flag knowledge under the toolchain directory.  See
# EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS below.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# CMAKE_EXPORT_COMPILE_COMMANDS must be set before targets are created.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Interface targets (populated by <toolchain>/common.cmake) --------
add_library(eas_common_compile INTERFACE)
target_compile_definitions(eas_common_compile INTERFACE CONFIG_KCONFIG)

add_library(eas_common_link INTERFACE)

# Arch fragments append to these; they start empty and are populated by
# cmake/toolchains/<toolchain>/<arch>_arch.cmake below.
set(EAS_ARCH_CFLAGS "")
set(EAS_ARCH_LDFLAGS "")

# ---- Dispatch to the compiler-specific flag files --------------------
# EAS_TOOLCHAIN (gcc/clang/...) is the directory name under
# cmake/toolchains/; it is set by the top-level CMakeLists.txt before
# this include runs.  Each toolchain directory provides:
#   common.cmake       -- freestanding/-Os/-Wall/... (compiler-wide)
#   <arch>_arch.cmake  -- march/mabi/-mcmodel/... (arch, per-compiler)
if(NOT EAS_TOOLCHAIN)
    message(FATAL_ERROR "EAS_TOOLCHAIN is not set; the top-level CMakeLists.txt must set it.")
endif()

set(_eas_common_file ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/common.cmake)
if(NOT EXISTS ${_eas_common_file})
    message(FATAL_ERROR
        "No common flag file for toolchain '${EAS_TOOLCHAIN}'.\n"
        "Create cmake/toolchains/${EAS_TOOLCHAIN}/common.cmake "
        "(see gcc/common.cmake or clang/common.cmake as a template).")
endif()
include(${_eas_common_file})

# Arch-specific flags (needs CONFIG_* from Kconfig, so this must run
# after include(kconfig) in the top-level CMakeLists.txt).
if(CONFIG_ARCH)
    set(_eas_arch_file
        ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/${CONFIG_ARCH}_arch.cmake)
    if(NOT EXISTS ${_eas_arch_file})
        message(FATAL_ERROR
            "No arch flag file for toolchain '${EAS_TOOLCHAIN}'.\n"
            "Create cmake/toolchains/${EAS_TOOLCHAIN}/${CONFIG_ARCH}_arch.cmake "
            "(see gcc/riscv64_arch.cmake or clang/riscv64_arch.cmake as a template).")
    endif()
    include(${_eas_arch_file})
endif()
