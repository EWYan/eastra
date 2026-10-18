/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU b-l475e-iot01a (STM32L4x5) linker script
 *
 * Cortex-M memory layout: the vector table heads the flash (aliased
 * at 0x0 for the reset fetch), .data carries a load image in flash
 * that head.S copies into SRAM1, and the ISR stack + heap fill the
 * rest of RAM.
 *
 * Run through the C preprocessor (gcc -E -P) at build time; CONFIG_*
 * macros are injected via -imacros autoconf.h.
 */

#include <generated/autoconf.h>

OUTPUT_ARCH("arm")
ENTRY(Reset_Handler)

MEMORY
{
    /* STM32L4x5XG: 1 MiB flash.  Aliased at 0x0 when booting
     * from flash, which is how the reset vector fetch finds the
     * table at the flash base. */
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 1M
    /* SRAM1; SRAM2 (32 KiB at 0x10000000) stays unused. */
    RAM   (rwx) : ORIGIN = CONFIG_RAM_BASE, LENGTH = CONFIG_RAM_SIZE
}

PHDRS
{
    text PT_LOAD FLAGS(5);   /* R + X */
    data PT_LOAD FLAGS(6);   /* R + W */
}

SECTIONS
{
    . = ORIGIN(FLASH);

    .isr_vector : {
        KEEP(*(.isr_vector))
    } > FLASH :text

    .text : ALIGN(4) {
        KEEP(*(.text.boot))
        *(.text .text.*)
        PROVIDE(etext = .);
    } > FLASH :text

    .rodata : ALIGN(4) {
        *(.rodata .rodata.*)
    } > FLASH :text

    /* EAS_SYS_INIT entry table (include/eas/init.h): one region
     * per level, sorted by the decimal prio encoded in the section
     * name -- the three wildcard widths run 0-9, 10-99, 100-999 in
     * ascending numeric order (the Zephyr trick).  The entries are
     * const and never written, so the table stays in flash. */
    .eas_init : ALIGN(8) {
        __eas_init_start__ = .;
        __eas_init_EARLY_start__ = .;
        KEEP(*(SORT(.eas.init.EARLY.P_?)))
        KEEP(*(SORT(.eas.init.EARLY.P_??)))
        KEEP(*(SORT(.eas.init.EARLY.P_???)))
        __eas_init_PRE_SCHED_start__ = .;
        KEEP(*(SORT(.eas.init.PRE_SCHED.P_?)))
        KEEP(*(SORT(.eas.init.PRE_SCHED.P_??)))
        KEEP(*(SORT(.eas.init.PRE_SCHED.P_???)))
        __eas_init_SYSTEM_start__ = .;
        KEEP(*(SORT(.eas.init.SYSTEM.P_?)))
        KEEP(*(SORT(.eas.init.SYSTEM.P_??)))
        KEEP(*(SORT(.eas.init.SYSTEM.P_???)))
        __eas_init_APP_start__ = .;
        KEEP(*(SORT(.eas.init.APP.P_?)))
        KEEP(*(SORT(.eas.init.APP.P_??)))
        KEEP(*(SORT(.eas.init.APP.P_???)))
        __eas_init_end__ = .;
    } > FLASH :text

    /* Typo guard: any .eas.init.* input the table above did not
     * consume (an undefined level token in EAS_SYS_INIT) lands
     * here and fails the link instead of silently never running. */
    .eas_init_orphan : ALIGN(8) {
        KEEP(*(SORT(.eas.init.*)))
    } > FLASH :text
    ASSERT(SIZEOF(.eas_init_orphan) == 0,
           "EAS_SYS_INIT: undefined init level")

    /* Shell command table must not be collected away. */
    .data : ALIGN(4) {
        _sdata = .;
        __eas_shell_cmd_start__ = .;
        KEEP(*(SORT(.eas.shell.cmd.*)))
        __eas_shell_cmd_end__ = .;
        *(.data .data.*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH :data
    _sidata = LOADADDR(.data);

    .bss (NOLOAD) : ALIGN(4) {
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > RAM :data

    /* Boot / ISR stack (handlers run on the MSP), then the heap
     * fills the rest of RAM. */
    . = ALIGN(8);
    __isr_stack_bottom__ = .;
    . += CONFIG_ISR_STACK_SIZE;
    __isr_stack_top__ = .;

    . = ALIGN(8);
    __heap_start__ = .;
    __heap_end__   = ORIGIN(RAM) + LENGTH(RAM);

    PROVIDE(end = .);

    /DISCARD/ : { *(.note.GNU-stack) }
}
