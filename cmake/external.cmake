#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# External content: named through the environment (set once per
# shell) or explicitly per configure:
#
#   EAS_MANIFEST (env) / -DEAS_MANIFEST=<file>     the manifest file
#   EAS_EXTERNAL_ROOT (env) / -DEAS_EXTERNAL_ROOT=<dir>  root holding
#                                                   manifest.yaml
#
# A direct manifest wins (its directory is the content root).
# Either way the build needs no per-product CMake entry -- the user
# directory stays pure data.
#
# eastra builds as a pure platform repository: application code
# and third-party sources live OUTSIDE the tree, in a user-chosen
# directory (a sibling of the checkout, its parent, anywhere but
# inside it), described by a manifest the build integrates:
#
#   <external root>/
#       manifest.yaml       assembly manifest (contract below)
#       third_party/        third-party checkouts
#       apps/               product applications
#
# The manifest is YAML; scripts/external/parse_manifest.py renders
# it into CMake variables at configure time:
#
#   projects:               one entry per repository --
#     name                  exported as EAS_EXT_<NAME> (upper case,
#                           dashes to underscores), the source
#                           location eastra's integrators consume
#                           (e.g. fatfs -> EAS_EXT_FATFS)
#     url, rev              pins: where a checkout comes from and
#                           which revision it must sit at
#     path                  location relative to the manifest
#     is_eas_module         optional (default false): the checkout
#                           also joins the MODULES resolution (full
#                           cmake/kconfig integration; must carry
#                           CMakeLists.txt + prj.conf)
#   modules:                module directories; they join the
#                           -DMODULES resolution (each needs
#                           CMakeLists.txt + prj.conf, gates itself
#                           on its own CONFIG_* symbol, and its
#                           Kconfig -- if any -- is sourced into the
#                           tree by run_kconfig.py, so nothing in
#                           eastra knows module names)
#
# scripts/external/repos.py manages the checkouts against those pins
# (status / clone / alignment) -- the build never fetches anything
# itself.
#
# Without EAS_EXTERNAL_ROOT the build stays self-contained; configs
# whose integrators need external sources fail with a hint pointing
# here.
#

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(EAS_EXT_MODULES "")

# Environment defaults (per-configure -D / cache wins over env).
if(NOT EAS_MANIFEST AND DEFINED ENV{EAS_MANIFEST})
    set(EAS_MANIFEST $ENV{EAS_MANIFEST})
endif()
if(NOT EAS_EXTERNAL_ROOT AND DEFINED ENV{EAS_EXTERNAL_ROOT})
    set(EAS_EXTERNAL_ROOT $ENV{EAS_EXTERNAL_ROOT})
endif()

# A direct manifest path wins: its directory is the content root.
if(EAS_MANIFEST)
    cmake_path(ABSOLUTE_PATH EAS_MANIFEST NORMALIZE)
    if(NOT EXISTS ${EAS_MANIFEST})
        message(FATAL_ERROR
            "EAS_MANIFEST '${EAS_MANIFEST}' does not exist.")
    endif()
    cmake_path(GET EAS_MANIFEST PARENT_PATH EAS_EXTERNAL_ROOT)
endif()

if(EAS_EXTERNAL_ROOT)
    cmake_path(ABSOLUTE_PATH EAS_EXTERNAL_ROOT NORMALIZE)
    if(NOT IS_DIRECTORY ${EAS_EXTERNAL_ROOT})
        message(FATAL_ERROR
            "EAS_EXTERNAL_ROOT '${EAS_EXTERNAL_ROOT}' is not a directory.")
    endif()
    cmake_path(IS_PREFIX EAS_ROOT ${EAS_EXTERNAL_ROOT} _eas_ext_inside)
    if(_eas_ext_inside)
        message(FATAL_ERROR
            "EAS_EXTERNAL_ROOT must live OUTSIDE eastra: "
            "'${EAS_EXTERNAL_ROOT}' is inside '${EAS_ROOT}'.")
    endif()

    set(EAS_EXT_MANIFEST ${EAS_EXTERNAL_ROOT}/manifest.yaml)
    if(NOT EXISTS ${EAS_EXT_MANIFEST})
        message(FATAL_ERROR
            "EAS_EXTERNAL_ROOT has no manifest.yaml.  Create one like:\n"
            "  projects:\n"
            "    - name: fatfs\n"
            "        # url/rev are pins for scripts/external/repos.py\n"
            "      path: third_party/fatfs\n"
            "  apps: []\n"
            "See cmake/external.cmake for the full contract.")
    endif()

    # manifest.yaml -> CMake variables (EAS_EXT_* paths, EAS_EXT_APPS).
    set(EAS_EXT_FRAGMENT ${CMAKE_BINARY_DIR}/eas_external.cmake)
    execute_process(
        COMMAND ${Python3_EXECUTABLE}
                ${EAS_ROOT}/scripts/external/parse_manifest.py
                ${EAS_EXT_MANIFEST} ${EAS_EXT_FRAGMENT}
        RESULT_VARIABLE _eas_ext_parse_rc)
    if(NOT _eas_ext_parse_rc EQUAL 0)
        message(FATAL_ERROR
            "parsing ${EAS_EXT_MANIFEST} failed (PyYAML installed?).")
    endif()
    include(${EAS_EXT_FRAGMENT})

    # The manifest names the platform checkout it assembles; a build
    # entering a different eastra is almost certainly a mistake.
    if(EAS_EXT_PLATFORM AND NOT EAS_EXT_PLATFORM STREQUAL EAS_ROOT)
        message(FATAL_ERROR
            "manifest platform is '${EAS_EXT_PLATFORM}' but this build "
            "runs from '${EAS_ROOT}' -- configure the checkout the "
            "manifest declares, or fix its platform: path.")
    endif()

    # Every EAS_EXT_* the manifest declared must point somewhere that
    # exists -- fail here, listing all of them, rather than deep
    # inside an integrator with a bare path error.
    set(_eas_ext_missing "")
    get_cmake_property(_eas_ext_vars VARIABLES)
    foreach(_eas_ext_var ${_eas_ext_vars})
        if(NOT _eas_ext_var MATCHES "^EAS_EXT_[A-Z0-9_]+$")
            continue()
        endif()
        if(_eas_ext_var STREQUAL "EAS_EXT_MODULES"
           OR _eas_ext_var STREQUAL "EAS_EXT_MANIFEST"
           OR _eas_ext_var STREQUAL "EAS_EXTERNAL_ROOT")
            continue()
        endif()
        if(NOT EXISTS "${${_eas_ext_var}}")
            list(APPEND _eas_ext_missing
                 "  ${_eas_ext_var} = ${${_eas_ext_var}}")
        endif()
    endforeach()
    if(_eas_ext_missing)
        message(FATAL_ERROR
            "manifest.yaml points at missing checkouts (manage them "
            "with scripts/external/repos.py, or fix the paths):\n"
            "${_eas_ext_missing}")
    endif()

    # External modules join the MODULES resolution; modules.cmake
    # validates the entries (prj.conf present and so on).
    foreach(_eas_ext_module ${EAS_EXT_MODULES})
        list(APPEND MODULES ${_eas_ext_module})
    endforeach()

    # Manifest edits (new pins, new projects, new apps) reconfigure.
    set_property(DIRECTORY APPEND PROPERTY
                 CMAKE_CONFIGURE_DEPENDS ${EAS_EXT_MANIFEST})

    message(STATUS "external root: ${EAS_EXTERNAL_ROOT}")
else()
    set(EAS_EXT_MANIFEST "")
endif()
