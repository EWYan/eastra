/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ALIENTEK Explorer STM32F407ZGT6 linker script
 *
 * Cortex-M memory layout: the vector table heads the flash (aliased
 * at 0x0 for the reset fetch), .data carries a load image in flash
 * that head.S copies into SRAM, and the ISR stack + heap fill the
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
    /* STM32F407ZG: 1 MiB flash.  Aliased at 0x0 when booting
     * from flash, which is how the reset vector fetch finds the
     * table at the flash base. */
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 1M
    /* 112 KiB SRAM1 + 16 KiB SRAM2, contiguous.  The 64 KiB CCM
     * at 0x10000000 (no generic DMA access) stays unused. */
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
