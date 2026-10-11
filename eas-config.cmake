#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#
# find_package(Eas) -- the app-entry build.  A product app is a
# directory with CMakeLists.txt + prj.conf (+ optional Kconfig), and
# its CMakeLists is the build entry:
#
#   cmake_minimum_required(VERSION 3.24)
#   find_package(Eas REQUIRED HINTS ${EAS_BASE} $ENV{EAS_BASE})
#   project(my_product C ASM)
#   # ... eas_library() calls for the app's own sources ...
#
# The assembly is carried by EAS_BASE / EAS_MANIFEST: environment
# variables set once per shell, or -D flags per configure (which
# win).  EAS_BASE names this checkout (the find_package hint, both
# channels listed so either works); EAS_MANIFEST feeds the external
# content pipeline (cmake/external.cmake applies the same -D-over-
# environment precedence).
#
# This config runs in the caller's (the app's) scope and performs
# the whole pre-project pipeline through cmake/bootstrap.cmake --
# board fragment, toolchain selection, external content, apps (the
# calling directory joins as one), Kconfig -- because the FIRST
# project() call loads CMAKE_TOOLCHAIN_FILE and everything it reads
# must exist by then.  The app's literal project() satisfies CMake's
# top-level requirement; cmake/platform.cmake (the post-project
# body: image, subdirectories, apps loop) is scheduled to run at its
# end through CMAKE_PROJECT_INCLUDE.  No module mechanism: what the
# manifest does not name does not exist to the build.
#

set(EAS_ROOT ${CMAKE_CURRENT_LIST_DIR})

# The calling directory joins the build as a module: its prj.conf
# merges into the configuration and its Kconfig (if any) joins the
# tree.  cmake/platform.cmake's module loop skips it -- it is the
# entry, already on processing, and registers its own sources after
# project() itself.
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/prj.conf)
    message(FATAL_ERROR
        "find_package(Eas): the app directory "
        "'${CMAKE_CURRENT_SOURCE_DIR}' needs a prj.conf.")
endif()
list(APPEND MODULES ${CMAKE_CURRENT_SOURCE_DIR})

list(APPEND CMAKE_MODULE_PATH ${EAS_ROOT}/cmake)
include(${EAS_ROOT}/cmake/bootstrap.cmake)

# Runs at the end of the app's project() call (single-shot guard
# inside), in the app's top-level scope.
set(CMAKE_PROJECT_INCLUDE ${EAS_ROOT}/cmake/platform.cmake)
