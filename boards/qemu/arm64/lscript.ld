/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief QEMU virt AArch64 linker script
 *
 * QEMU's -kernel loads the ELF segments at their linked addresses
 * and starts CPU0 at the ELF entry in EL2.  The script places
 * text/rodata/data/bss contiguously starting at the RAM base and
 * carves out the boot stack and the kernel heap from the remaining
 * RAM.
 *
 * Run through the C preprocessor (gcc -E -P) at build time; CONFIG_*
 * macros are injected via -imacros autoconf.h.
 */

#include <generated/autoconf.h>

OUTPUT_ARCH("aarch64")
ENTRY(_start)

MEMORY
{
    RAM (rwx) : ORIGIN = CONFIG_RAM_BASE, LENGTH = CONFIG_RAM_SIZE
}

PHDRS
{
    text PT_LOAD FLAGS(5);   /* R + X */
    data PT_LOAD FLAGS(6);   /* R + W */
}

SECTIONS
{
    . = CONFIG_RAM_BASE;

    .text : {
        KEEP(*(.text.boot))
        *(.text .text.*)
        PROVIDE(etext = .);
    } > RAM :text

    .rodata : ALIGN(16) {
        *(.rodata .rodata.*)
    } > RAM :text

    /* EAS_SYS_INIT entry table (include/eas/init.h): one region
     * per level, sorted by the decimal prio encoded in the section
     * name -- the three wildcard widths run 0-9, 10-99, 100-999 in
     * ascending numeric order (the Zephyr trick). */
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
    } > RAM :text

    /* Typo guard: any .eas.init.* input the table above did not
     * consume (an undefined level token in EAS_SYS_INIT) lands
     * here and fails the link instead of silently never running. */
    .eas_init_orphan : ALIGN(8) {
        KEEP(*(SORT(.eas.init.*)))
    } > RAM :text
    ASSERT(SIZEOF(.eas_init_orphan) == 0,
           "EAS_SYS_INIT: undefined init level")

    .data : ALIGN(16) {
        . = ALIGN(16);
        __eas_shell_cmd_start__ = .;
        KEEP(*(SORT(.eas.shell.cmd.*)))
        __eas_shell_cmd_end__ = .;
        *(.data .data.*)
    } > RAM :data

    .bss (NOLOAD) : ALIGN(16) {
        __bss_start__ = .;
        *(.bss .bss.*)
        *(COMMON)
        __bss_end__ = .;
    } > RAM :data

    /* Boot / ISR stack, then the heap fills the rest of RAM. */
    . = ALIGN(16);
    __isr_stack_bottom__ = .;
    . += CONFIG_ISR_STACK_SIZE;
    __isr_stack_top__ = .;

    . = ALIGN(16);
    __heap_start__ = .;
    __heap_end__   = ORIGIN(RAM) + LENGTH(RAM);

    PROVIDE(end = .);
}
