#
# Copyright (c) 2026 eastra contributors
#
# Common helpers for the eastra build.
#

# eas_library(<name>
#     SOURCES s1 s2 ...
#     [CONFIG <symbol>]        # library-level Kconfig guard
#     [DEPENDS dep1 dep2 ...]
#     [WHOLE_ARCHIVE])
#
# Creates a static library from SOURCES.  If CONFIG <symbol> is given
# and CONFIG_<symbol> is not set, an empty INTERFACE library is
# created instead so that downstream target_link_libraries() still
# works.
#
# For per-source Kconfig gating, use target_sources() with a plain
# if() after eas_library() -- that is more readable than a parallel
# CONFIGS list and is the standard CMake pattern.
#
# Example:
#   eas_library(eas_kernel
#       SOURCES init.c sched.c thread.c
#       DEPENDS eas_heap
#   )
#   if(CONFIG_EAS_MALLOC_DEFAULT_HEAP)
#       target_sources(eas_kernel PRIVATE mm.c)
#   endif()
function(eas_library name)
    cmake_parse_arguments(EAS_LIB "WHOLE_ARCHIVE" "CONFIG" "SOURCES;DEPENDS" ${ARGN})

    if(NOT EAS_LIB_SOURCES)
        message(FATAL_ERROR "eas_library(${name}): no SOURCES given")
    endif()

    # Library-level gate: emit an empty INTERFACE library when the
    # config symbol is not set, so links against ${name} still resolve.
    if(EAS_LIB_CONFIG AND NOT CONFIG_${EAS_LIB_CONFIG})
        add_library(${name} INTERFACE)
        if(EAS_LIB_DEPENDS)
            target_link_libraries(${name} INTERFACE ${EAS_LIB_DEPENDS})
        endif()
        return()
    endif()

    add_library(${name} STATIC ${EAS_LIB_SOURCES})
    target_link_libraries(${name} PUBLIC eas_includes)
    if(EAS_LIB_DEPENDS)
        target_link_libraries(${name} PUBLIC ${EAS_LIB_DEPENDS})
    endif()
    if(EAS_LIB_WHOLE_ARCHIVE)
        set_property(TARGET ${name} PROPERTY EAS_WHOLE_ARCHIVE TRUE)
    endif()
endfunction()

# eas_whole_archive_flag(<target> <out_var>)
#
# Expands to the linker flags that force-embed <target>'s objects.
# Usage:  target_link_libraries(app PRIVATE ${flags}).
function(eas_whole_archive_flag target out_var)
    get_property(_whole TARGET ${target} PROPERTY EAS_WHOLE_ARCHIVE)
    if(_whole)
        set(${out_var}
            -Wl,--whole-archive $<TARGET_FILE:${target}> -Wl,--no-whole-archive
            PARENT_SCOPE)
    else()
        set(${out_var} ${target} PARENT_SCOPE)
    endif()
endfunction()
