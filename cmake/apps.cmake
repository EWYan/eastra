#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# App selection for the eastra build.
#
# APPS chooses what to build on top of the board's hardware config:
# each entry is a directory (its prj.conf is merged, e.g. a sample's
# self-enable), a .config fragment file directly, or a group
# directory: a directory without its own prj.conf selects every
# immediate subdirectory that looks like an app (has CMakeLists.txt
# and prj.conf), so -DAPPS=samples enables the whole samples tree.
# Later entries win: -DAPPS="samples/audio;samples/blink".  The
# build tree's .config stays the working copy, but every
# regeneration re-applies the fragments -- values they set are
# pinned over menuconfig edits.
#
# Two lists go out:
#
#   EAS_APPS     the entries themselves -- the top-level CMakeLists
#                adds directory entries to the build
#   EAS_APP_CONF the .config fragments they contribute -- consumed
#                by cmake/kconfig.cmake, which merges them into the
#                configuration on every (re)generation
#
# Relative entry paths are taken against the top-level source
# directory.  Must run before cmake/kconfig.cmake: the fragments are
# needed for the first-configure generation.

set(EAS_APPS "")
set(EAS_APP_CONF "")
foreach(_eas_app ${APPS})
    get_filename_component(_eas_app "${_eas_app}" ABSOLUTE)

    if(IS_DIRECTORY "${_eas_app}" AND NOT EXISTS "${_eas_app}/prj.conf")
        # Group: every immediate subdirectory that looks like an app.
        # file(GLOB) orders lexicographically, keeping the expansion
        # deterministic.
        set(_eas_group "")
        file(GLOB _eas_children LIST_DIRECTORIES true "${_eas_app}/*")
        foreach(_eas_child ${_eas_children})
            if(IS_DIRECTORY "${_eas_child}"
               AND EXISTS "${_eas_child}/CMakeLists.txt"
               AND EXISTS "${_eas_child}/prj.conf")
                list(APPEND EAS_APPS "${_eas_child}")
                list(APPEND EAS_APP_CONF "${_eas_child}/prj.conf")
                list(APPEND _eas_group "${_eas_child}")
            endif()
        endforeach()
        list(LENGTH _eas_group _eas_group_n)
        if(_eas_group_n EQUAL 0)
            message(FATAL_ERROR
                "APPS entry ${_eas_app} is a group with no apps "
                "(expected subdirectories with CMakeLists.txt and prj.conf)")
        endif()
        continue()
    endif()

    if(IS_DIRECTORY "${_eas_app}")
        set(_eas_fragment "${_eas_app}/prj.conf")
    else()
        set(_eas_fragment "${_eas_app}")
    endif()
    if(NOT EXISTS ${_eas_fragment})
        message(FATAL_ERROR
            "APPS entry has no ${_eas_fragment}")
    endif()
    list(APPEND EAS_APPS ${_eas_app})
    list(APPEND EAS_APP_CONF ${_eas_fragment})
endforeach()
