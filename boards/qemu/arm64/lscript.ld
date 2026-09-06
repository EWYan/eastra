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
