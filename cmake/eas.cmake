#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Common helpers for the eastra build.
#

# eas_library(<name>
#     SOURCES s1 s2 ...
#     [CONFIG <symbol>]        # library-level Kconfig guard
#     [DEPENDS dep1 dep2 ...]
#     [WHOLE_ARCHIVE])         # link with --whole-archive
#
# Creates a static library from SOURCES and automatically registers it
# for linking into the kernel image (see eas_kernel_libs() below), so
# subdirectory CMakeLists.txt never have to touch EAS_KERNEL_LIBS.
#
# If CONFIG <symbol> is given and CONFIG_<symbol> is not set, an empty
# INTERFACE library is created instead so that downstream
# target_link_libraries() still works; it is not registered for
# linking (an INTERFACE library contributes nothing).
#
# WHOLE_ARCHIVE wraps the library in --whole-archive/--no-whole-archive
# at link time, for libraries that register content via linker sections
# (e.g. shell commands).
#
# DEPENDS records a build-order dependency only (add_dependencies):
# all kernel libraries are linked together inside one
# -Wl,--start-group ... --end-group in the top-level CMakeLists.txt,
# which resolves inter-library references, so DEPENDS does not need
# to add link dependencies (doing so would duplicate libraries on the
# link line).  Shared include paths come from the eas_include_flags
# interface target linked into every eas_library.
#
# For per-source Kconfig gating, use target_sources() with a plain
# if() after eas_library() -- that is more readable than a parallel
# CONFIGS list and is the standard CMake pattern.
function(eas_library name)
    cmake_parse_arguments(EAS_LIB "WHOLE_ARCHIVE" "CONFIG" "SOURCES;DEPENDS" ${ARGN})

    if(NOT EAS_LIB_SOURCES)
        message(FATAL_ERROR "eas_library(${name}): no SOURCES given")
    endif()

    # Library-level gate: emit an empty INTERFACE library when the
    # config symbol is not set, so links against ${name} still resolve.
    # Nothing to register for linking -- an INTERFACE library adds no
    # objects to the kernel image.
    if(EAS_LIB_CONFIG AND NOT CONFIG_${EAS_LIB_CONFIG})
        add_library(${name} INTERFACE)
        return()
    endif()

    add_library(${name} STATIC ${EAS_LIB_SOURCES})
    target_link_libraries(${name} PUBLIC eas_include_flags eas_compile_flags)
    if(EAS_LIB_DEPENDS)
        add_dependencies(${name} ${EAS_LIB_DEPENDS})
    endif()

    # Register for linking into the kernel image.  WHOLE_ARCHIVE is
    # expressed as a generator expression so the wrapping survives
    # expansion inside -Wl,--start-group ... --end-group.  The ELF's
    # link line reads this property deferred, at the end of the
    # configure (see cmake/platform.cmake), so registrations from
    # entry-mode calls -- an app's own eas_library()s, which run
    # after project() returns -- land inside the group too.
    if(EAS_LIB_WHOLE_ARCHIVE)
        set_property(GLOBAL APPEND PROPERTY EAS_KERNEL_LIBS
            "$<LINK_LIBRARY:WHOLE_ARCHIVE,${name}>")
    else()
        set_property(GLOBAL APPEND PROPERTY EAS_KERNEL_LIBS "${name}")
    endif()
endfunction()

# eas_kernel_libs()
#   Returns the list of libraries registered by eas_library() across
#   all subdirectories, suitable for passing to target_link_libraries().
#   Intended to be called once, from the top-level CMakeLists.txt,
#   after all add_subdirectory() calls.
function(eas_kernel_libs outvar)
    get_property(libs GLOBAL PROPERTY EAS_KERNEL_LIBS)
    set(${outvar} "${libs}" PARENT_SCOPE)
endfunction()
