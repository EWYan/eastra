#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_serial
    SOURCES
        uart.c
        uart_16550.c
    CONFIGS
        EAS_SERIAL
        EAS_UART_16550
)
