#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# App selection for the eastra build.
#
# APPS chooses what to build on top of the board's hardware config:
# each entry is a directory (its prj.conf is merged, e.g. a sample's
# self-enable) or a .config fragment file directly.  Later entries
# win: -DAPPS="samples/audio;samples/blink".  The build tree's
# .config stays the working copy, but every regeneration re-applies
# the fragments -- values they set are pinned over menuconfig edits.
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
