#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the lvgl shell command registers through a linker
# section and references no symbols itself.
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
