#
# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
#

# WHOLE_ARCHIVE: the bt shell command is registered through a
# linker section and references no symbols itself.
eas_library(eas_sample_bt_bleprph
    SOURCES
        bleprph.c
    CONFIG SAMPLE_BT_BLEPRPH
    DEPENDS eas_bluetooth
    WHOLE_ARCHIVE
)

if(CONFIG_SAMPLE_BT_BLEPRPH)
    target_include_directories(eas_sample_bt_bleprph PRIVATE
        ${EAS_BT_NIMBLE_INCLUDE}
    )
endif()
