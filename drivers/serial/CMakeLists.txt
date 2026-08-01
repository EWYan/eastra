#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_serial
    SOURCES
        uart.c
        uart_16550.c
    CONFIG EAS_SERIAL
    CONFIGS
        -
        EAS_UART_16550
)
