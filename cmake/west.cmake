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
# Each manifest project is also exported as EAS_WEST_<NAME> (name
# upper-cased, dashes to underscores) pointing at its clone, so
# west.yml stays the single source of truth for project paths --
# consumers never hardcode third_party/... again.  A project whose
# clone is missing (west update not run) is simply not exported;
# the consumers' guards turn that into the bootstrap hint.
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

    # Parse the projects section of west.yml (name/path pairs; the
    # remotes and self sections are skipped) and export each
    # project's workspace path.  Line-oriented on purpose: the
    # manifest's shape here is fixed, and CMake carries no YAML.
    file(STRINGS ${EAS_ROOT}/west.yml _eas_west_manifest_lines)
    set(_eas_west_section "")
    set(_eas_west_project "")
    foreach(_eas_west_line IN LISTS _eas_west_manifest_lines)
        if(_eas_west_line MATCHES "^  projects:")
            set(_eas_west_section projects)
        elseif(_eas_west_line MATCHES "^  self:")
            set(_eas_west_section self)
        elseif(_eas_west_section STREQUAL "projects")
            if(_eas_west_line MATCHES "^[ \t]*-[ \t]*name:[ \t]*([A-Za-z0-9_.-]+)")
                set(_eas_west_project ${CMAKE_MATCH_1})
            elseif(_eas_west_line MATCHES "^[ \t]*path:[ \t]*([A-Za-z0-9_./-]+)" AND _eas_west_project)
                if(EXISTS ${EAS_WEST_TOPDIR}/${CMAKE_MATCH_1})
                    string(TOUPPER ${_eas_west_project} _eas_west_var)
                    string(REPLACE "-" "_" _eas_west_var ${_eas_west_var})
                    set(EAS_WEST_${_eas_west_var} ${EAS_WEST_TOPDIR}/${CMAKE_MATCH_1})
                    message(STATUS "west project ${_eas_west_project}: ${EAS_WEST_TOPDIR}/${CMAKE_MATCH_1}")
                endif()
                set(_eas_west_project "")
            endif()
        endif()
    endforeach()
    unset(_eas_west_section)
    unset(_eas_west_project)
    unset(_eas_west_manifest_lines)
    unset(_eas_west_line)
    unset(_eas_west_var)
endif()
