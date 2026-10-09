/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Nordic nRF5340 DK (application core) linker script
 *
 * Cortex-M memory layout: the vector table heads the code flash
 * (the app core fetches its reset vector at 0x0), .data carries a
 * load image in flash that head.S copies into SRAM, and the ISR
 * stack + heap fill the rest of RAM.
 *
 * Run through the C preprocessor (gcc -E -P) at build time; CONFIG_*
 * macros are injected via -imacros autoconf.h.
 */

#include <generated/autoconf.h>

OUTPUT_ARCH("arm")
ENTRY(Reset_Handler)

MEMORY
{
    /* nRF5340-QKAA application core: 1 MiB XIP code flash at 0x0. */
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 1M
    /* Application-core SRAM.  With the Bluetooth subsystem enabled
     * the top of RAM is the RPMsg shared memory the network core
     * co-owns, so the kernel image (and its heap) stop below
     * CONFIG_BT_HCI_IPC_SHM_BASE. */
#ifdef CONFIG_BLUETOOTH
    RAM   (rwx) : ORIGIN = CONFIG_RAM_BASE, LENGTH = (CONFIG_BT_HCI_IPC_SHM_BASE - CONFIG_RAM_BASE)
#else
    RAM   (rwx) : ORIGIN = CONFIG_RAM_BASE, LENGTH = CONFIG_RAM_SIZE
#endif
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
