#
# Copyright (c) 2026 eastra contributors
#
# Common helpers for the eastra build.
#

# eas_library(<name>
#     SOURCES s1 s2 ...
#     [CONFIG <symbol>]        # library-level Kconfig guard
#     [DEPENDS dep1 dep2 ...])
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
# For --whole-archive linking of a library (e.g. one that registers
# content via linker sections), use the $<LINK_LIBRARY:WHOLE_ARCHIVE>
# generator expression in target_link_libraries():
#
#   target_link_libraries(app PRIVATE $<LINK_LIBRARY:WHOLE_ARCHIVE,lib>)
#
# This requires CMake >= 3.24 and removes the need for any custom
# whole-archive helper.
function(eas_library name)
    cmake_parse_arguments(EAS_LIB "" "CONFIG" "SOURCES;DEPENDS" ${ARGN})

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
endfunction()
