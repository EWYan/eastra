# Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
"""DT generation declaration for the NS16550 UART driver.

Consumed by scripts/dt/gen_dt.py as data: which DT nodes this driver
claims (COMPATIBLE), which Jinja2 template renders its configuration
file (TEMPLATE), and the generated file name (OUTPUT).  PREFIX seeds
the variable-name prefix offered to the template.
"""

COMPATIBLE = "ns16550a"
TEMPLATE = "uart_16550.dt.jinja2"
OUTPUT = "uart_16550_dt.c"
PREFIX = "dt_uart_16550"
