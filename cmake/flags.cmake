#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Compiler / linker flag framework.
#
# Included once from the top-level CMakeLists.txt, after project() has
# identified the compiler (CMAKE_C_COMPILER_ID) and after Kconfig has
# populated CONFIG_*.  Creates three INTERFACE targets that carry flags
# to every eas_library() and the kernel image:
#
#   eas_include_flags  -- header search paths (-I)
#   eas_compile_flags  -- compile options (-Os, -Wall, arch flags, ...)
#   eas_link_flags     -- link options (-nostdlib, --gc-sections, ...)
#
# Compiler-specific flags live in cmake/toolchains/<toolchain>/<toolchain>.cmake
# and are included here by EAS_TOOLCHAIN (gcc, clang, ...).
#
# Architecture-specific flags (march/mabi/-mcmodel/...) are accumulated
# by the toolchain file (cmake/toolchains/<toolchain>/<arch>.cmake) in
# EAS_ARCH_CFLAGS / EAS_ARCH_LDFLAGS -- Kconfig runs before project()
# so CONFIG_* is available at toolchain-file load time.  Those variables
# are applied to the INTERFACE targets here.

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# CMAKE_EXPORT_COMPILE_COMMANDS must be set before targets are created.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ---- Optional compiler cache -------------------------------------------
# Opt in per configure:
#   -DEAS_USE_CCACHE=ON             ccache from PATH
#   -DEAS_USE_CCACHE=<program>      a specific launcher (e.g. sccache)
# A -Werror tree rebuilt across boards and configurations recompiles a
# lot; fronting the compiler with a cache takes that cost out of the
# edit-build loop.  The launcher only fronts the command line, so the
# cross compilers are used unchanged.  Runs here, before any target is
# created, so every eas_library() and the kernel image pick it up.
if(EAS_USE_CCACHE)
    if(EAS_USE_CCACHE MATCHES "^(ON|TRUE|1|YES)$")
        set(EAS_CCACHE_NAME ccache)
    else()
        set(EAS_CCACHE_NAME "${EAS_USE_CCACHE}")
    endif()
    find_program(EAS_CCACHE_PROGRAM "${EAS_CCACHE_NAME}" REQUIRED)
    # Launcher variables, not target properties: they initialize each
    # target created after this point (C and ASM both go through the
    # same cross gcc).
    set(CMAKE_C_COMPILER_LAUNCHER   "${EAS_CCACHE_PROGRAM}")
    set(CMAKE_ASM_COMPILER_LAUNCHER "${EAS_CCACHE_PROGRAM}")
    message(STATUS "compiler cache: ${EAS_CCACHE_PROGRAM}")
endif()

# ---- Interface targets (populated by <toolchain>/<toolchain>.cmake) ---
add_library(eas_include_flags INTERFACE)
add_library(eas_compile_flags INTERFACE)
add_library(eas_link_flags INTERFACE)

# ---- Include paths ------------------------------------------------------
# Shared header search paths consumed by every eas_library().
target_include_directories(eas_include_flags INTERFACE
    ${EAS_ROOT}/include
    ${EAS_ROOT}/arch/${ARCH}/include
    ${CMAKE_BINARY_DIR}/include          # generated/autoconf.h
)
# The built-in libc's headers only when it is the selected libc;
# under CONFIG_LIBC_EXTERNAL they would shadow the toolchain's
# <string.h>/<stdlib.h> (its include dir precedes the system
# defaults).
if(NOT CONFIG_LIBC_EXTERNAL)
    target_include_directories(eas_include_flags INTERFACE
        ${EAS_ROOT}/lib/libc/eas/include
    )
endif()
# Board headers are part of the public API surface (board.h hooks
# consumed by samples and tests), so a board's include directory is
# shared globally when it exists.
if(EXISTS ${EAS_ROOT}/boards/${BOARD}/include)
    target_include_directories(eas_include_flags INTERFACE
        ${EAS_ROOT}/boards/${BOARD}/include
    )
endif()
add_dependencies(eas_include_flags eas_kconfig)

# Populated by the toolchain file (<toolchain>/<arch>.cmake); starts
# empty if the toolchain file set none.
if(NOT EAS_ARCH_CFLAGS)
    set(EAS_ARCH_CFLAGS "")
endif()
if(NOT EAS_ARCH_LDFLAGS)
    set(EAS_ARCH_LDFLAGS "")
endif()

# ---- Dispatch to the compiler-specific flag file ---------------------
# EAS_TOOLCHAIN (gcc/clang/...) is the directory name under
# cmake/toolchains/; it is set by the top-level CMakeLists.txt before
# this include runs.
if(NOT EAS_TOOLCHAIN)
    message(FATAL_ERROR "EAS_TOOLCHAIN is not set; the top-level CMakeLists.txt must set it.")
endif()

set(_eas_common_flags ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/common.cmake)
if(NOT EXISTS ${_eas_common_flags})
    message(FATAL_ERROR
        "No flag file for toolchain '${EAS_TOOLCHAIN}'.\n"
        "Create cmake/toolchains/${EAS_TOOLCHAIN}/common.cmake "
        "(see gcc/common.cmake or clang/common.cmake as a template.")
endif()
include(${_eas_common_flags})

# Apply the arch flags accumulated by the toolchain file.
if(EAS_ARCH_CFLAGS)
    target_compile_options(eas_compile_flags INTERFACE ${EAS_ARCH_CFLAGS})
endif()
if(EAS_ARCH_LDFLAGS)
    target_link_options(eas_link_flags INTERFACE ${EAS_ARCH_LDFLAGS})
endif()
