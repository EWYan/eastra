#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# West workspace discovery.
#
# eastra is a west "manifest repository": when it lives inside a
# west workspace (the directory above it, holding .west/ and the
# third-party projects declared in west.yml), consumers such as the
# FatFS build need the workspace root to locate those sibling
# sources.  Walk up from the source tree looking for .west/ and
# export EAS_WEST_TOPDIR -- empty when built standalone, since west
# is optional: only configs pulling third-party sources require a
# workspace (and fail with a hint when it is missing).
#

set(EAS_WEST_TOPDIR "")

set(_eas_west_dir ${EAS_ROOT})
while(TRUE)
    if(EXISTS ${_eas_west_dir}/.west)
        set(EAS_WEST_TOPDIR ${_eas_west_dir})
        break()
    endif()
    cmake_path(GET _eas_west_dir PARENT_PATH _eas_west_parent)
    if(_eas_west_parent STREQUAL _eas_west_dir)
        break()
    endif()
    set(_eas_west_dir ${_eas_west_parent})
endwhile()

if(EAS_WEST_TOPDIR)
    message(STATUS "west workspace: ${EAS_WEST_TOPDIR}")
endif()
