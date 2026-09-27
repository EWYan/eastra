#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# eastra top-level CMake build.
#
#   Target (bare-metal firmware):
#     cmake -B build/qemu_riscv64 -DBOARD=qemu/riscv64 -GNinja
#     cmake --build build/qemu/riscv64
#
#   Boot under QEMU / edit config / host tests:
#     cmake --build build/qemu/riscv64 --target qemu
#     cmake --build build/qemu/riscv64 --target menuconfig
#     cmake --build build/qemu/riscv64 --target test
#
#   Use -DEAS_TOOLCHAIN=clang to select clang/lld instead of gcc.

cmake_minimum_required(VERSION 3.24)

set(EAS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

if(NOT BOARD)
    message(FATAL_ERROR
        "No board selected. Configure with -DBOARD=<board>, e.g.\n"
        "  cmake -B build/qemu/riscv64 -DBOARD=qemu/riscv64\n"
        "For host-side unit tests use test/host instead:\n"
        "  cmake -B build_host -S test/host")
endif()

# Load the board fragment early -- before project() -- because it
# declares ARCH, which determines the cross toolchain.
set(EAS_BOARD_CMAKE ${EAS_ROOT}/boards/${BOARD}/board.cmake)
if(NOT EXISTS ${EAS_BOARD_CMAKE})
    message(FATAL_ERROR
        "boards/${BOARD}/board.cmake is missing.\n"
        "Every board must declare its architecture.")
endif()
include(${EAS_BOARD_CMAKE})

# ARCH is needed by kconfig.cmake (exported as ARCH env var for
# kconfiglib's $(ARCH) expansion) before project() runs, so it is set
# in boards/${BOARD}/board.cmake (included above).

# Select the toolchain: prefer an explicit -DCMAKE_TOOLCHAIN_FILE from
# the user; otherwise derive it from the compiler (EAS_TOOLCHAIN, gcc
# by default) and the board's architecture (ARCH), giving a
# file path of cmake/toolchains/<compiler>/<arch>.cmake.
#   cmake -DBOARD=qemu/riscv64                       # gcc/riscv.cmake
#   cmake -DBOARD=qemu/riscv64 -DEAS_TOOLCHAIN=clang # clang/riscv.cmake
if(NOT EAS_TOOLCHAIN)
    set(EAS_TOOLCHAIN gcc)
endif()
if(NOT CMAKE_TOOLCHAIN_FILE AND ARCH)
    set(CMAKE_TOOLCHAIN_FILE
        ${EAS_ROOT}/cmake/toolchains/${EAS_TOOLCHAIN}/${ARCH}.cmake)
endif()

list(APPEND CMAKE_MODULE_PATH ${EAS_ROOT}/cmake)

# Resolve -DAPPS before Kconfig: both the kconfig step (the .config
# fragments) and the add_subdirectory loop below (the app entries)
# consume what cmake/apps.cmake produces.
include(apps)

# Run Kconfig before project() so CONFIG_* is available when the
# toolchain file (riscv.cmake) is loaded by project() -- this lets
# arch flags that depend on CONFIG_ARCH_RISCV_MARCH/_MABI live in the
# toolchain file itself rather than a separate post-Kconfig fragment.
include(kconfig)   # sets CONFIG_* (uses ARCH env var)
include(west)      # sets EAS_WEST_TOPDIR when inside a west workspace

project(eastra C ASM)

# Export compile_commands.json for IDE / clangd support, and mirror it
# to the source root automatically after every build so editors find it
# without a per-board path.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Base name of the final kernel image and its derived artifacts
# (.elf, .asm, .sym, .map).  Board CMakeLists (qemu launch target)
# read EAS_ELF_TARGET for the ELF name instead of hard-coding the string,
# so renaming the image only touches this one definition.
set(EAS_IMAGE eastra CACHE INTERNAL "Kernel image base name")
set(EAS_ELF_TARGET ${EAS_IMAGE}.elf CACHE INTERNAL "Kernel ELF target")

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

include(eas)       # eas_library()
include(flags)  # compile/link flags (eas_compile_flags / eas_link_flags)
include(targets)  # menuconfig / defconfig / ... targets
include(dt)     # device-tree driver config generation (eas_dt)

# Linker-script-specific link flags.  The generic -nostdlib/-static/
# --gc-sections flags live in cmake/flags.cmake (eas_link_flags);
# only the script path and map output are specific to the ELF target.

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

# Apps (samples, business features) enter the build only through
# -DAPPS: directory entries are added as subdirectories and gate
# themselves on their own CONFIG_* symbol inside (eas_library emits
# an empty INTERFACE library when it is not set), file entries
# contribute configuration only.  cmake knows nothing else about
# samples/ or any other app tree.
set(_eas_app_dirs "")
foreach(EAS_APP ${EAS_APPS})
    if(NOT IS_DIRECTORY "${EAS_APP}"
       OR NOT EXISTS "${EAS_APP}/CMakeLists.txt")
        continue()
    endif()
    # The same directory can arrive twice (a group expansion plus the
    # sample listed explicitly, say) -- add_subdirectory would error,
    # while the fragments keep their later-wins repetition.
    if(NOT "${EAS_APP}" IN_LIST _eas_app_dirs)
        list(APPEND _eas_app_dirs "${EAS_APP}")
        add_subdirectory(${EAS_APP})
    endif()
endforeach()

add_subdirectory(test/target)

# Collect every library registered by eas_library() above.
eas_kernel_libs(EAS_KERNEL_LIBS)

# ---- Kernel image -----------------------------------------------------
#
# The ELF has no source files of its own: every translation unit lives
# in one of the eas_library() targets collected in EAS_KERNEL_LIBS.
# The board entry points (eas_board_init / eas_board_main) are pulled
# in from libeas_board because head.S references them via "call", a
# normal symbol relocation the linker traces from the ENTRY(_boot)
# root -- no WHOLE_ARCHIVE needed.
add_executable(${EAS_ELF_TARGET}
    ${EAS_LINKER_SCRIPT}
)
# The ELF target owns no source files (every TU lives in a
# eas_library()), so tell CMake the link language explicitly --
# otherwise it cannot infer it and the generate step fails.
set_target_properties(${EAS_ELF_TARGET} PROPERTIES LINKER_LANGUAGE C)

# When the built-in libc is disabled (CONFIG_LIBC_EXTERNAL), link
# the toolchain-provided C library (newlib/picolibc) for string/mem.
if(CONFIG_LIBC_EXTERNAL)
    set(EAS_EXT_LIBC c)
else()
    set(EAS_EXT_LIBC "")
endif()

target_link_libraries(${EAS_ELF_TARGET} PRIVATE
    eas_link_flags
    -Wl,--start-group
    ${EAS_KERNEL_LIBS}
    -Wl,--end-group
    gcc ${EAS_EXT_LIBC}
)
set_target_properties(${EAS_ELF_TARGET} PROPERTIES
    LINK_DEPENDS ${EAS_LINKER_SCRIPT}
)

# Disassembly, sorted symbol table, and compile_commands.json sync.
# -d (executable sections only, not -D): data-as-code disassembly both
# bloats the listing and trips binutils assertions on some targets.
add_custom_command(TARGET ${EAS_ELF_TARGET} POST_BUILD
    COMMAND ${CMAKE_OBJDUMP} -d ${EAS_ELF_TARGET} > ${EAS_IMAGE}.asm
    COMMAND ${CMAKE_NM} -n ${EAS_ELF_TARGET} > ${EAS_IMAGE}.sym
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_BINARY_DIR}/compile_commands.json
            ${EAS_ROOT}/compile_commands.json
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Generating ${EAS_IMAGE}.asm / ${EAS_IMAGE}.sym, syncing compile_commands.json"
)
