/* SPDX-License-Identifier: Apache-2.0 */
#include <eas/arch.h>
#include <eas/drivers/uart.h>
#include <generated/dt_devices.h>
#include "tricore.h"
#include "tc3xx_soc.h"

void eas_board_init(void)
{
	tc3xx_soc_init();
	tc_irq_init();
	DT_ALIAS_SERIAL0_INIT();
	uart_console_set(DT_CONSOLE);
	for (const char *p = "\r\n[eastra] TC397 CPU0 boot\r\n"; *p; p++)
		arch_putc(*p);
}
