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
# Compiler-specific flags live in cmake/toolchains/flags/<id>.cmake and are
# included here by CMAKE_C_COMPILER_ID (GNU, Clang, Tasking, ...).
# This keeps each compiler's spelling in its own file; adding a new
# compiler only requires adding one file under cmake/toolchains/flags/.
#
# Architecture-specific flags (march/mabi/-mcmodel/...) are NOT set
# here -- they live in arch/<arch>/arch.cmake, which may further
# dispatch to arch/<arch>/flags/<id>.cmake for per-compiler arch
# differences.  See EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS below.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# CMAKE_EXPORT_COMPILE_COMMANDS must be set before targets are created.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Interface targets (populated by flags/<id>.cmake) --------------
add_library(eas_common_compile INTERFACE)
target_compile_definitions(eas_common_compile INTERFACE CONFIG_KCONFIG)

add_library(eas_common_link INTERFACE)

# Arch fragments append to these; they start empty and are populated by
# arch/<arch>/arch.cmake.
set(EAS_ARCH_CFLAGS "")
set(EAS_ARCH_LDFLAGS "")

# ---- Dispatch to the compiler-specific flag file ---------------------
if(NOT CMAKE_C_COMPILER_ID)
    message(FATAL_ERROR "CMAKE_C_COMPILER_ID is not set; project() must run first.")
endif()

set(_eas_compiler_file ${EAS_ROOT}/cmake/toolchains/flags/${CMAKE_C_COMPILER_ID}.cmake)
if(NOT EXISTS ${_eas_compiler_file})
    message(FATAL_ERROR
        "No flag file for compiler '${CMAKE_C_COMPILER_ID}'.\n"
        "Create cmake/toolchains/flags/${CMAKE_C_COMPILER_ID}.cmake (see gcc.cmake "
        "or clang.cmake as a template).")
endif()
include(${_eas_compiler_file})
