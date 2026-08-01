#
# Copyright (c) 2026 eastra contributors
#
# eastra top-level CMake build.
#
#   Target (bare-metal firmware):
#     cmake -B build/qemu_riscv64 -DBOARD=qemu_riscv64 -GNinja
#     cmake --build build/qemu_riscv64
#
#   Or via the convenience wrapper:
#     make BOARD=qemu_riscv64
#     make BOARD=qemu_riscv64 qemu
#     make BOARD=qemu_riscv64 menuconfig
#
#   Host unit tests (native compiler, no BOARD):
#     cmake -B build_host -S test/host
#     cmake --build build_host
#     ctest --test-dir build_host --output-on-failure

cmake_minimum_required(VERSION 3.24)

set(EAS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

if(NOT BOARD)
    message(FATAL_ERROR
        "No board selected. Configure with -DBOARD=<board>, e.g.\n"
        "  cmake -B build/qemu_riscv64 -DBOARD=qemu_riscv64\n"
        "For host-side unit tests use test/host instead:\n"
        "  cmake -B build_host -S test/host")
endif()

# Load the board fragment early -- before project() -- because it
# declares EAS_BOARD_ARCH, which determines the cross toolchain.
set(EAS_BOARD_CMAKE ${EAS_ROOT}/boards/${BOARD}/board.cmake)
if(NOT EXISTS ${EAS_BOARD_CMAKE})
    message(FATAL_ERROR
        "boards/${BOARD}/board.cmake is missing.\n"
        "Every board must declare its architecture.")
endif()
include(${EAS_BOARD_CMAKE})

# ARCH is needed by kconfig.cmake (exported as ARCH env var for
# kconfiglib's $(ARCH) expansion) before project() runs, so set it now.
set(ARCH ${EAS_BOARD_ARCH})

# Select the toolchain: prefer an explicit -DCMAKE_TOOLCHAIN_FILE from
# the user; otherwise derive it from the compiler (EAS_TOOLCHAIN, gcc
# by default) and the board's architecture (EAS_BOARD_ARCH), giving a
# file path of cmake/toolchains/<compiler>/<arch>.cmake.
#   cmake -DBOARD=qemu_riscv64                       # gcc/riscv.cmake
#   cmake -DBOARD=qemu_riscv64 -DEAS_TOOLCHAIN=clang # clang/riscv.cmake
if(NOT EAS_TOOLCHAIN)
    set(EAS_TOOLCHAIN gcc)
endif()
if(NOT CMAKE_TOOLCHAIN_FILE AND EAS_BOARD_ARCH)
    set(CMAKE_TOOLCHAIN_FILE
        ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/${EAS_BOARD_ARCH}.cmake)
endif()

list(APPEND CMAKE_MODULE_PATH ${EAS_ROOT}/cmake)

# Run Kconfig before project() so CONFIG_* is available when the
# toolchain file (riscv.cmake) is loaded by project() -- this lets
# arch flags that depend on CONFIG_ARCH_RISCV_MARCH/_MABI live in the
# toolchain file itself rather than a separate post-Kconfig fragment.
include(kconfig)   # sets CONFIG_* (uses ARCH env var)

project(eastra C ASM)

include(eas)       # eas_library()
include(${EAS_ROOT}/cmake/toolchains/flags.cmake)  # common compile/link flags (eas_common_*)

# ---- Include paths ----------------------------------------------------
#
# eas_includes carries the shared include directories and is linked
# (PUBLIC) into every eas_library().  It also pulls in the common
# compile options via eas_common_compile, so each library inherits
# freestanding/-Os/-Wall + arch flags without per-target boilerplate.
add_library(eas_includes INTERFACE)
target_link_libraries(eas_includes INTERFACE eas_common_compile)
target_include_directories(eas_includes INTERFACE
    ${EAS_ROOT}/include
    ${EAS_ROOT}/kernel
    ${EAS_ROOT}/lib/libc/eas/include
    ${CMAKE_BINARY_DIR}/include          # generated/autoconf.h
    ${EAS_ROOT}/arch/${CONFIG_ARCH}
    ${EAS_ROOT}/arch/${CONFIG_ARCH}/include
    ${EAS_ROOT}/boards/${BOARD}
    ${EAS_ROOT}/boards/${BOARD}/include
)
add_dependencies(eas_includes eas_kconfig)

# ---- Linker script ----------------------------------------------------

# The linker script is run through the C preprocessor (gcc -E -P) at
# build time.  CONFIG_* macros are injected via -imacros autoconf.h,
# so the script can use #include / #ifdef / CONFIG_* directly -- no
# CMake @VAR@ substitution needed.  This mirrors how Zephyr and Linux
# handle their linker scripts.
set(EAS_LINKER_SCRIPT_SRC ${EAS_ROOT}/boards/${BOARD}/lscript.ld)
set(EAS_LINKER_SCRIPT    ${CMAKE_BINARY_DIR}/lscript.ld)

add_custom_command(
    OUTPUT ${EAS_LINKER_SCRIPT}
    COMMAND ${CMAKE_C_COMPILER}
            -x assembler-with-cpp
            -E -P
            -imacros ${EAS_AUTOCONF_H}
            -I${CMAKE_BINARY_DIR}/include
            -DLINKER_SCRIPT
            ${EAS_LINKER_SCRIPT_SRC}
            -o ${EAS_LINKER_SCRIPT}
    DEPENDS ${EAS_LINKER_SCRIPT_SRC} ${EAS_AUTOCONF_H}
    COMMENT "Preprocessing linker script"
)

# Linker-script-specific link flags.  The generic -nostdlib/-static/
# --gc-sections flags live in cmake/toolchains/flags.cmake (eas_common_link);
# only the script path and map output depend on files defined here.
set(EAS_LINK_FLAGS
    -T ${EAS_LINKER_SCRIPT}
    -Wl,-Map=${CMAKE_BINARY_DIR}/eastra.map
)

# ---- Subdirectories ---------------------------------------------------
#
# Each eas_library() call inside a subdirectory auto-registers itself
# for linking into the kernel image (see eas_kernel_libs() in
# cmake/eas.cmake), so subdirectory CMakeLists.txt never have to touch
# EAS_KERNEL_LIBS -- adding a new driver or subsystem only requires a
# eas_library() call in that subsystem's CMakeLists.txt.

add_subdirectory(lib)
add_subdirectory(kernel)
add_subdirectory(drivers)
add_subdirectory(subsys)
add_subdirectory(arch)
add_subdirectory(boards)
add_subdirectory(test)

# Collect every library registered by eas_library() above.
eas_kernel_libs(EAS_KERNEL_LIBS)

# ---- Kernel image -----------------------------------------------------

add_executable(eastra.elf
    ${EAS_ROOT}/boards/${BOARD}/main.c
    ${EAS_LINKER_SCRIPT}
)

# When the built-in libc is disabled (CONFIG_LIBC_EXTERNAL), link
# the toolchain-provided C library (newlib/picolibc) for string/mem.
if(CONFIG_LIBC_EXTERNAL)
    set(EAS_EXT_LIBC c)
else()
    set(EAS_EXT_LIBC "")
endif()

target_link_libraries(eastra.elf PRIVATE
    eas_common_link
    -Wl,--start-group
    ${EAS_KERNEL_LIBS}
    -Wl,--end-group
    gcc ${EAS_EXT_LIBC}
)
target_link_options(eastra.elf PRIVATE
    ${EAS_LINK_FLAGS}
)
set_target_properties(eastra.elf PROPERTIES
    LINK_DEPENDS ${EAS_LINKER_SCRIPT}
)

# Disassembly and sorted symbol table.
add_custom_command(TARGET eastra.elf POST_BUILD
    COMMAND ${CMAKE_OBJDUMP} -D eastra.elf > eastra.asm
    COMMAND ${CMAKE_NM} -n eastra.elf > eastra.sym
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Generating eastra.asm / eastra.sym"
)

# ---- Convenience targets ----------------------------------------------

# Derive the QEMU binary name from the XLEN: qemu-system-riscv32 / riscv64.
if(CONFIG_ARCH_RISCV_XLEN_32)
    set(EAS_QEMU_SYSTEM qemu-system-riscv32)
else()
    set(EAS_QEMU_SYSTEM qemu-system-riscv64)
endif()
find_program(EAS_QEMU_PROGRAM ${EAS_QEMU_SYSTEM})
if(EAS_QEMU_PROGRAM)
    add_custom_target(qemu
        COMMAND ${EAS_QEMU_PROGRAM} -machine virt -bios none
                -kernel eastra.elf -m 128M -nographic -smp 1
        DEPENDS eastra.elf
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        USES_TERMINAL
    )
endif()
