#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# Dual mode by construction (the apps/ble_demo shape): this
# directory is a standalone build entry
#   cmake -S samples/application/lvgl_demo -B build/lvgl_demo -DBOARD=<board>
# (needs -DMANIFEST: the lvgl third-party checkout lives outside
# the platform tree), or a module selected with
# -DMODULES=samples/application/lvgl_demo -- the sample overrides
# the board's weak main(), so at most one application sample may
# be linked into an image (a second fails the link with a
# duplicate main); never group-expand samples/application.
cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    get_filename_component(EAS_BASE_HINT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
    find_package(Eas REQUIRED HINTS ${EAS_BASE} ${EAS_BASE_HINT} $ENV{EAS_BASE})

    project(lvgl_demo C ASM)
endif()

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
