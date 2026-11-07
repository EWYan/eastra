#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# The post-project build body, shared by the two build entries (see
# cmake/bootstrap.cmake): everything from the compile-commands
# export down to the kernel ELF image.  Runs in the top-level scope
# of whichever CMakeLists included it -- the platform's own
# (standalone) or a product entry stub's (external content root) --
# after project(<name> C ASM) and bootstrap.cmake.
#
# Expects EAS_ROOT, BOARD, the bootstrap outputs (CONFIG_*,
# EAS_APPS, EAS_AUTOCONF_H, ...) and the compilers detected by
# project().
#

# Single-shot: with an app entry (find_package(Eas), see
# eas-config.cmake) this file runs through CMAKE_PROJECT_INCLUDE --
# once per project() call -- so guard against repeats.
if(EAS_PLATFORM_DONE)
    return()
endif()
set(EAS_PLATFORM_DONE TRUE)

# Export compile_commands.json for IDE / clangd support, and mirror
# it to the entry's source root automatically after every build so
# editors find it without a per-board path.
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
            -Wno-trigraphs
            -imacros ${EAS_AUTOCONF_H}
            -I${CMAKE_BINARY_DIR}/include
            -DLINKER_SCRIPT
            ${EAS_LINKER_SCRIPT_SRC}
            -o ${EAS_LINKER_SCRIPT}
    DEPENDS ${EAS_LINKER_SCRIPT_SRC} ${EAS_AUTOCONF_H}
    COMMENT "Preprocessing linker script"
)

include(eas)       # eas_library()
include(flags)     # compile/link flags (eas_compile_flags / eas_link_flags)
include(targets)   # menuconfig / defconfig / ... targets
include(dt)        # device-tree driver config generation (eas_dt)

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
#
# Anchored at EAS_ROOT (not relative): this file can run from a
# product entry stub's scope, where relative paths would resolve
# against the stub's directory.  The explicit binary dirs are then
# mandatory (source outside the including directory).
add_subdirectory(${EAS_ROOT}/lib lib)
add_subdirectory(${EAS_ROOT}/kernel kernel)
add_subdirectory(${EAS_ROOT}/drivers drivers)
add_subdirectory(${EAS_ROOT}/subsys subsys)
add_subdirectory(${EAS_ROOT}/arch arch)
add_subdirectory(${EAS_ROOT}/boards boards)

# Modules (samples, product code, config fragments) enter the
# build only through -DMODULES or the manifest: directory entries
# are added as subdirectories and gate themselves on their own
# CONFIG_* symbol inside (eas_library emits an empty INTERFACE
# library when it is not set), file entries contribute
# configuration only.  cmake knows nothing else about samples/ or
# any other module tree.
set(_eas_module_dirs "")
foreach(EAS_MODULE ${EAS_MODULES})
    # The app-entry directory itself is already on processing (it
    # is CMAKE_SOURCE_DIR, the top level); skip it here.
    if("${EAS_MODULE}" STREQUAL "${CMAKE_SOURCE_DIR}")
        continue()
    endif()
    if(NOT IS_DIRECTORY "${EAS_MODULE}"
       OR NOT EXISTS "${EAS_MODULE}/CMakeLists.txt")
        continue()
    endif()
    # The same directory can arrive twice (a group expansion plus
    # the module listed explicitly, say) -- add_subdirectory would
    # error, while the fragments keep their later-wins repetition.
    if(NOT "${EAS_MODULE}" IN_LIST _eas_module_dirs)
        list(APPEND _eas_module_dirs "${EAS_MODULE}")
        # Always give an explicit binary directory: from an app
        # entry's scope even in-tree modules are out-of-tree (the
        # current source directory is the app, not the platform).
        # The name derives from the module's location, not its bare
        # basename -- two modules sharing one (apps/foo vs
        # samples/foo) would otherwise map to the same binary
        # directory.  In-tree modules keep their checkout-relative
        # path (samples/blink), external-root modules their
        # root-relative one (apps/ble_demo).
        set(_eas_module_bindir "")
        cmake_path(IS_PREFIX EAS_ROOT "${EAS_MODULE}" _eas_mod_prefixed)
        if(_eas_mod_prefixed)
            cmake_path(RELATIVE_PATH EAS_MODULE
                       BASE_DIRECTORY ${EAS_ROOT}
                       OUTPUT_VARIABLE _eas_module_bindir)
        elseif(EAS_EXTERNAL_ROOT)
            cmake_path(IS_PREFIX EAS_EXTERNAL_ROOT "${EAS_MODULE}"
                       _eas_mod_prefixed)
            if(_eas_mod_prefixed)
                cmake_path(RELATIVE_PATH EAS_MODULE
                           BASE_DIRECTORY ${EAS_EXTERNAL_ROOT}
                           OUTPUT_VARIABLE _eas_module_bindir)
            endif()
        endif()
        if(NOT _eas_module_bindir)
            # Outside both roots (a bare -DMODULES=<dir> from
            # anywhere else): a sanitized absolute path keeps the
            # binary directory unique.  Separators are already
            # normalized to "/" by cmake/modules.cmake's
            # get_filename_component(ABSOLUTE), so only the drive
            # colon needs replacing (on top of the slashes).
            set(_eas_module_bindir "${EAS_MODULE}")
            string(REPLACE ":" "_" _eas_module_bindir "${_eas_module_bindir}")
            string(REPLACE "/" "_" _eas_module_bindir "${_eas_module_bindir}")
        endif()
        add_subdirectory(${EAS_MODULE} ${_eas_module_bindir})
    endif()
endforeach()

add_subdirectory(${EAS_ROOT}/test/target test/target)

# Every library registered by eas_library() is collected into the
# ELF's link line below (deferred, so late -- entry-mode -- calls
# are included).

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

# The link line is assembled at the END of the configure.  In entry
# mode (an app or application sample as the build entry, see
# eas-config.cmake) the entry's own eas_library() calls run after
# project() returns -- i.e. after this file -- and their libraries
# register into EAS_KERNEL_LIBS afterwards; a deferred read sees the
# complete list and places them INSIDE the --start-group, where they
# resolve against the other kernel libraries.  (Appending at link
# time instead would drop them behind --end-group, where ld's
# left-to-right archive resolution cannot see the group's symbols.)
function(eas_assemble_elf_link elf_target)
    eas_kernel_libs(_eas_kernel_libs)
    target_link_libraries(${elf_target} PRIVATE
        eas_link_flags
        # gcc/libc inside the group: the toolchain libc's objects
        # (e.g. newlib's _close_r) reference the syscall shim in
        # the kernel libraries, and the group iteration is what
        # lets ld resolve across archives in both directions.
        -Wl,--start-group
        ${_eas_kernel_libs}
        gcc ${EAS_EXT_LIBC}
        -Wl,--end-group
    )
endfunction()
cmake_language(DEFER CALL eas_assemble_elf_link ${EAS_ELF_TARGET})

set_target_properties(${EAS_ELF_TARGET} PROPERTIES
    LINK_DEPENDS ${EAS_LINKER_SCRIPT}
)

# Disassembly and sorted symbol table.  On-demand OUTPUT-based
# targets instead of POST_BUILD: generating them on every link taxes
# the edit-build-flash cycle, and a debugging session rarely needs a
# fresh listing.  -d (executable sections only, not -D):
# data-as-code disassembly both bloats the listing and trips binutils
# assertions on some targets.
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/${EAS_IMAGE}.asm
    COMMAND ${CMAKE_OBJDUMP} -d ${EAS_ELF_TARGET} > ${EAS_IMAGE}.asm
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    DEPENDS ${EAS_ELF_TARGET}
    COMMENT "Disassembling ${EAS_ELF_TARGET} -> ${EAS_IMAGE}.asm"
)
add_custom_command(
    OUTPUT ${CMAKE_BINARY_DIR}/${EAS_IMAGE}.sym
    COMMAND ${CMAKE_NM} -n ${EAS_ELF_TARGET} > ${EAS_IMAGE}.sym
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    DEPENDS ${EAS_ELF_TARGET}
    COMMENT "Sorting symbols of ${EAS_ELF_TARGET} -> ${EAS_IMAGE}.sym"
)
add_custom_target(asm DEPENDS ${CMAKE_BINARY_DIR}/${EAS_IMAGE}.asm)
add_custom_target(sym DEPENDS ${CMAKE_BINARY_DIR}/${EAS_IMAGE}.sym)

# compile_commands.json sync: cheap (copy_if_different), so it stays
# on every build -- editors find it at the platform root for every
# entry mode (the database carries absolute source paths, so the one
# file at EAS_ROOT covers app entries as well).
add_custom_command(TARGET ${EAS_ELF_TARGET} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_BINARY_DIR}/compile_commands.json
            ${EAS_ROOT}/compile_commands.json
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    COMMENT "Syncing compile_commands.json"
)
