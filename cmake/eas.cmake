#
# Copyright (c) 2026 eastra contributors
#
# Common helpers for the eastra build.
#

# eas_library(<name> [SOURCES s1 s2 ...]
#                   [DEPENDS dep1 dep2 ...]
#                   [CONFIG <symbol>]            # library-level guard
#                   [CONFIGS cfg1 cfg2 ...]      # per-source guards
#                   [WHOLE_ARCHIVE])
#
# Creates a static library from SOURCES.  Source inclusion can be
# guarded at two granularities:
#
#   CONFIG <symbol>    -- library-level: if CONFIG_<symbol> is not set,
#                         the entire library becomes INTERFACE (empty).
#
#   CONFIGS c1 c2 ...  -- per-source: each source is included only if
#                         CONFIG_<cN> is set.  A CONFIGS entry of "-"
#                         marks an unconditional source.  When CONFIGS
#                         is omitted, all sources are unconditional.
#
# CONFIG and CONFIGS may be combined: CONFIG gates the whole library,
# CONFIGS filters individual sources within it.
function(eas_library name)
    cmake_parse_arguments(EAS_LIB "WHOLE_ARCHIVE" "CONFIG" "SOURCES;DEPENDS;CONFIGS" ${ARGN})

    if(NOT EAS_LIB_SOURCES)
        message(FATAL_ERROR "eas_library(${name}): no SOURCES given")
    endif()

    # Library-level gate.
    if(EAS_LIB_CONFIG AND NOT CONFIG_${EAS_LIB_CONFIG})
        add_library(${name} INTERFACE)
        if(EAS_LIB_DEPENDS)
            target_link_libraries(${name} INTERFACE ${EAS_LIB_DEPENDS})
        endif()
        return()
    endif()

    list(LENGTH EAS_LIB_SOURCES _nsrcs)
    if(EAS_LIB_CONFIGS)
        list(LENGTH EAS_LIB_CONFIGS _ncfgs)
        if(NOT _nsrcs EQUAL _ncfgs)
            message(FATAL_ERROR
                "eas_library(${name}): SOURCES (${_nsrcs}) and CONFIGS "
                "(${_ncfgs}) must have the same length")
        endif()
    endif()

    set(_enabled_srcs "")
    math(EXPR _last "${_nsrcs} - 1")
    foreach(i RANGE ${_last})
        list(GET EAS_LIB_SOURCES ${i} _src)
        if(EAS_LIB_CONFIGS)
            list(GET EAS_LIB_CONFIGS ${i} _cfg)
        else()
            set(_cfg "-")
        endif()

        if(_cfg STREQUAL "-")
            list(APPEND _enabled_srcs ${_src})
        elseif(CONFIG_${_cfg})
            list(APPEND _enabled_srcs ${_src})
        endif()
    endforeach()

    if(NOT _enabled_srcs)
        add_library(${name} INTERFACE)
        if(EAS_LIB_DEPENDS)
            target_link_libraries(${name} INTERFACE ${EAS_LIB_DEPENDS})
        endif()
        return()
    endif()

    add_library(${name} STATIC ${_enabled_srcs})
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
