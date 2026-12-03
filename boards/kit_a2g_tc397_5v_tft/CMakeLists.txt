# SPDX-License-Identifier: Apache-2.0
eas_library(eas_board
    SOURCES system.c main.c tlf35584.c
        ${EAS_ROOT}/soc/tc3xx/soc.c
        ${EAS_ROOT}/soc/tc3xx/soc_boot.S
    CONFIG BOARD_KIT_A2G_TC397_5V_TFT
)
target_include_directories(eas_include_flags INTERFACE ${EAS_ROOT}/soc/tc3xx)
