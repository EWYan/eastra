/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Nordic nRF5340 DK board initialization
 *
 * Board hook called by eas_boot() (kernel/init.c) after the reset
 * handler has copied .data and cleared .bss.  The clock bring-up
 * takes the application core from its 64 MHz reset source to the
 * full 128 MHz (SysTick counts HCLK, so it must run before the
 * kernel arms the tick); the UARTE generates its own baud clock
 * and muxes its PSEL pins inside its (early) device init -- so
 * beyond that this board only sequences the DT instances and the
 * console on top of them.
 */

#include <stdbool.h>
#include <stdint.h>

#include <eas/config.h>
#include "board.h"

#include <generated/dt_devices.h>
#include <eas/console.h>
#include <eas/drivers/uart.h>
#include <eas/sys/printk.h>
#include <sys_io.h>

/* ---- nRF5340 clock / regulator bring-up ------------------------- */

#define NRF_FICR_BASE  0x00FF0000u
#define NRF_CLOCK_BASE 0x50005000u

/** CLOCK.HFCLKCTRL: HCLK = HFCLK128M / 2^HCLK. */
#define NRF_CLOCK_HFCLKCTRL (NRF_CLOCK_BASE + 0x558u)
#define NRF_CLOCK_HCLK_DIV1 0u /* 128 MHz (1 = Div2: the 64 MHz reset state) */
#define NRF_SPU_BASE        0x50003000u

/** CLOCK.LFCLKSRC: 0 = LFRC, 1 = LFXO, 2 = synthesized from HFCLK. */
#define NRF_CLOCK_LFCLKSRC       (NRF_CLOCK_BASE + 0x518u)
#define NRF_CLOCK_LFCLKSRC_SYNTH 2u

/** CLOCK.HFCLKSRC / HFCLK192MSRC: 0 = internal oscillator, 1 =
 * XOSC32M (the 32 MHz crystal). */
#define NRF_CLOCK_HFCLKSRC         (NRF_CLOCK_BASE + 0x514u)
#define NRF_CLOCK_HFCLK192MSRC     (NRF_CLOCK_BASE + 0x580u)
#define NRF_CLOCK_HFCLKSRC_XOSC32M 1u

#define NRF_CLOCK_TASKS_HFCLKSTART    (NRF_CLOCK_BASE + 0x000u)
#define NRF_CLOCK_TASKS_LFCLKSTART    (NRF_CLOCK_BASE + 0x008u)
#define NRF_CLOCK_EVENTS_HFCLKSTARTED (NRF_CLOCK_BASE + 0x100u)
#define NRF_CLOCK_EVENTS_LFCLKSTARTED (NRF_CLOCK_BASE + 0x104u)

/** SPU.EXTDOMAIN[0].PERM: bit 4 = SECATTR (network-core bus accesses
 * carry the Secure attribute, so it may reach the shared RAM). */
#define NRF_SPU_EXTDOMAIN0_PERM    (NRF_SPU_BASE + 0x440u)
#define SPU_EXTDOMAIN_PERM_SECATTR (1u << 4)

static bool eng_a_silicon(void)
{
	/* Engineering A samples (FICR.INFO series 0x07, revision
	 * 0x02) carry errata 42 and 64; production silicon does not
	 * (nrf53_erratas.h). */
	return sys_read32(NRF_FICR_BASE + 0x130u) == 0x07u &&
	       sys_read32(NRF_FICR_BASE + 0x134u) == 0x02u;
}

/**
 * Take HCLK from the 64 MHz reset source to the full 128 MHz.
 * Sequence mirrors Nordic's MDK SystemInit
 * (system_nrf5340_application.c); the UARTE baud generator is
 * clocked independently, so the console line rate is unaffected.
 *
 * Sleep behavior note: in WFI the SoC gates HCLK, and SysTick --
 * which counts that very clock -- freezes with the core asleep.
 * With nothing else pending there is then no wake source at all:
 * the tick never fires, sleepers never wake, and the system only
 * stirs when a debugger or a UART byte kicks it (observed on the DK
 * as a test_kernel stall one line after the last console output;
 * triggering POWER TASKS_CONSTLAT did not keep HCLK up in WFI on
 * this board).  This SoC therefore selects ARM_IDLE_NO_WFI and the
 * idle thread spins until the tick moves to the always-on
 * LFCLK-domain RTC, like Nordic's own stacks do.
 */
/** Busy-wait until @p reg reads non-zero. */
static void wait_reg_set(uintptr_t reg)
{
	while (sys_read32(reg) == 0u)
		;
}

/**
 * Bring up the clocks the whole SoC shares.
 *
 * The LF and HF clock sources belong to the application core: the
 * network core's firmware (e.g. Zephyr's hci_ipc) requests its LFCLK
 * synthesized from this core's always-on HFCLK192M, which is only
 * granted while this core itself runs the SYNTH source, and the
 * radio needs the 32 MHz crystal enabled here.  Zephyr's application
 * core does the equivalent at boot before releasing the network core
 * -- without it the network core parks forever in its clock-start
 * spin loop (observed: z_main_thread never initialized).
 */
static void clocks_shared_init(void)
{
	/* LFCLK: run SYNTH, derived from the always-on HFCLK192M, so
	 * it starts instantly and needs no 32 kHz crystal. */
	sys_write32(NRF_CLOCK_LFCLKSRC, NRF_CLOCK_LFCLKSRC_SYNTH);
	sys_write32(NRF_CLOCK_TASKS_LFCLKSTART, 1);
	wait_reg_set(NRF_CLOCK_EVENTS_LFCLKSTARTED);

	/* HFCLK64M/128M source: the 32 MHz crystal.  HCLK stays
	 * 128 MHz; only the reference moves off the internal
	 * oscillator. */
	sys_write32(NRF_CLOCK_HFCLK192MSRC, NRF_CLOCK_HFCLKSRC_XOSC32M);
	sys_write32(NRF_CLOCK_HFCLKSRC, NRF_CLOCK_HFCLKSRC_XOSC32M);
	sys_write32(NRF_CLOCK_TASKS_HFCLKSTART, 1);
	wait_reg_set(NRF_CLOCK_EVENTS_HFCLKSTARTED);

	/* Mark the network core's bus accesses Secure so it can reach
	 * the shared RAM once released (Zephyr's nrf53_cpunet_init). */
	sys_write32(NRF_SPU_EXTDOMAIN0_PERM, SPU_EXTDOMAIN_PERM_SECATTR);
}

static void clock_init(void)
{
	if (eng_a_silicon()) {
		/* Errata 64: VREGMAIN has an invalid configuration
		 * when the CPU runs at 128 MHz. */
		sys_write32(0x5000470Cu, 0x29u);
		sys_write32(0x5000473Cu, 0x03u);

		/* Errata 42: the HFCLKCTRL reset value is invalid;
		 * its write needs the approval key first. */
		sys_write32(0x50039530u, 0xBEEF0044u);
	}
	sys_write32(NRF_CLOCK_HFCLKCTRL, NRF_CLOCK_HCLK_DIV1);

	clocks_shared_init();
}

void eas_board_init(void)
{
	int dt_ret;

	clock_init();

	/* Every early-phase DT instance, dependencies first: the
	 * UARTE (pins muxed, RX armed, ISR registered) is the only
	 * one this board has.  dt_ret keeps the first error for
	 * after the console exists. */
	dt_ret = dt_init_early();

	/* Console path on top of the (already inited) console device:
	 * UARTE0 on P0.20/P0.22 via the interface MCU's VCOM
	 * USB-serial port. */
	uart_console_set(DT_CONSOLE);
	printk("\n[eastra] nrf5340dk boot (armv8-m, 128 MHz)\n");
	if (dt_ret != 0)
		printk("[eastra] device init failed: %d\n", dt_ret);
	console_init(DT_CONSOLE);
}
