#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Application samples are build ENTRIES only -- this file is the
# reference shape for developing your own application (the
# external-root product variant is apps/ble_demo): the application
# owns the build and overrides the board's weak main().
#
#   cmake -S samples/application/lvgl_demo -B build/lvgl_demo -DBOARD=<board>
#   (needs -DMANIFEST: the lvgl third-party checkout lives outside
#    the platform tree)
#
# Extra modules (e.g. the command demos) ride along from this
# entry with -DMODULES=samples/commands.  Being pulled in as a
# MODULES entry or by a group expansion is a usage error, not a
# second build mode.
cmake_minimum_required(VERSION 3.24)

if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    message(FATAL_ERROR
        "samples/application/lvgl_demo is a build entry only (it defines "
        "main): configure it with cmake -S samples/application/lvgl_demo, "
        "and select command demos with -DMODULES=samples/commands/... instead")
endif()

get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

project(lvgl_demo C ASM)

# WHOLE_ARCHIVE: the lvgl shell command and the weak-main override
# register through linker sections / unreferenced symbols, so the
# object would be dropped from the archive without it.
eas_library(eas_sample_lvgl_demo
    SOURCES
        main.c
    CONFIG SAMPLE_LVGL_DEMO
    DEPENDS eas_lvgl
    WHOLE_ARCHIVE
)

# The sample is an LVGL consumer: same include path and lv_conf.h
# selection as the lvgl library itself -- object layouts follow the
# configuration, so the options must match translation unit for
# translation unit.
if(CONFIG_LVGL)
    target_include_directories(eas_sample_lvgl_demo PRIVATE
        ${EAS_EXT_LVGL}
        ${EAS_ROOT}/subsys/lvgl
    )
    target_compile_definitions(eas_sample_lvgl_demo PRIVATE LV_CONF_INCLUDE_SIMPLE)
endif()
