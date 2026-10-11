#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# Module selection for the eastra build.
#
# MODULES chooses what to build on top of the board's hardware
# config: each entry is a directory (its prj.conf is merged, e.g. a
# sample's self-enable), a .config fragment file directly, or a
# group directory: a directory without its own prj.conf selects
# every immediate subdirectory that looks like a module (has
# CMakeLists.txt and prj.conf), so -DMODULES=samples enables the
# whole samples tree.  Later entries win:
# -DMODULES="samples/audio;samples/blink".  The build tree's
# .config stays the working copy, but every regeneration re-applies
# the fragments -- values they set are pinned over menuconfig edits.
#
# "App" stays reserved for the product application a product build
# enters with (see eas-config.cmake); a module is anything layered
# on top of the platform: an in-tree sample, a product directory
# declared in the manifest, a config fragment.
#
# Two lists go out:
#
#   EAS_MODULES     the entries themselves -- the top-level
#                   CMakeLists adds directory entries to the build
#   EAS_MODULE_CONF the .config fragments they contribute --
#                   consumed by cmake/kconfig.cmake, which merges
#                   them into the configuration on every
#                   (re)generation
#
# Relative entry paths are taken against the platform checkout.
# Must run before cmake/kconfig.cmake: the fragments are needed for
# the first-configure generation.
#

set(EAS_MODULES "")
set(EAS_MODULE_CONF "")
foreach(_eas_module ${MODULES})
    # Relative entries resolve against the platform checkout (not
    # the current source directory): a product app entry runs this
    # file from its own top-level scope.
    get_filename_component(_eas_module "${_eas_module}" ABSOLUTE BASE_DIR ${EAS_ROOT})

    if(IS_DIRECTORY "${_eas_module}" AND NOT EXISTS "${_eas_module}/prj.conf")
        # Group: every immediate subdirectory that looks like a
        # module.  file(GLOB) orders lexicographically, keeping the
        # expansion deterministic.
        set(_eas_group "")
        file(GLOB _eas_children LIST_DIRECTORIES true "${_eas_module}/*")
        foreach(_eas_child ${_eas_children})
            if(IS_DIRECTORY "${_eas_child}"
               AND EXISTS "${_eas_child}/CMakeLists.txt"
               AND EXISTS "${_eas_child}/prj.conf")
                list(APPEND EAS_MODULES "${_eas_child}")
                list(APPEND EAS_MODULE_CONF "${_eas_child}/prj.conf")
                list(APPEND _eas_group "${_eas_child}")
            endif()
        endforeach()
        list(LENGTH _eas_group _eas_group_n)
        if(_eas_group_n EQUAL 0)
            message(FATAL_ERROR
                "MODULES entry ${_eas_module} is a group with no "
                "modules (expected subdirectories with CMakeLists.txt "
                "and prj.conf)")
        endif()
        continue()
    endif()

    if(IS_DIRECTORY "${_eas_module}")
        set(_eas_fragment "${_eas_module}/prj.conf")
    else()
        set(_eas_fragment "${_eas_module}")
    endif()
    if(NOT EXISTS ${_eas_fragment})
        message(FATAL_ERROR
            "MODULES entry has no ${_eas_fragment}")
    endif()
    # The same entry may arrive twice (a product app entry's own
    # directory plus its manifest declaration, a group expansion
    # plus an explicit listing): keep one of each -- a Kconfig
    # osourced twice would redefine its symbols.
    if(NOT "${_eas_module}" IN_LIST EAS_MODULES)
        list(APPEND EAS_MODULES ${_eas_module})
    endif()
    if(NOT "${_eas_fragment}" IN_LIST EAS_MODULE_CONF)
        list(APPEND EAS_MODULE_CONF ${_eas_fragment})
    endif()
endforeach()
