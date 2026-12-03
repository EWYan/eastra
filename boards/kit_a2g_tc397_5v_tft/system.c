/* SPDX-License-Identifier: Apache-2.0 */
#include <eas/arch.h>
#include <eas/drivers/uart.h>
#include <generated/dt_devices.h>
#include "tricore.h"
#include "tc3xx_soc.h"
#include "tc3xx_tlf35584.h"

void eas_board_init(void)
{
	tc3xx_soc_init();
#ifdef DT_PMIC
	bool wwd_off = tlf35584_disable_window_watchdog(DT_PMIC);
#endif
	tc_irq_init();
	DT_ALIAS_SERIAL0_INIT();
	uart_console_set(DT_CONSOLE);
	for (const char *p = "\r\n[eastra] TC397 CPU0 boot\r\n"; *p; p++)
		arch_putc(*p);
#ifdef DT_PMIC
	const char *status =
		wwd_off ? "[TLF35584] WWD off\r\n" : "[TLF35584] WWD disable failed\r\n";
	for (const char *p = status; *p; p++)
		arch_putc(*p);
#endif
}
