#
# Copyright (c) 2026 eastra contributors
#

eas_library(eas_serial
    SOURCES
        uart.c
    CONFIG SERIAL
)

if(CONFIG_UART_16550)
    target_sources(eas_serial PRIVATE uart_16550.c)
endif()
