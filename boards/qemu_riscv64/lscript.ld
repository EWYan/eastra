/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief QEMU virt RISC-V64 linker script
 *
 * QEMU's @c -kernel jumps to 0x80000000 in M-mode with no paging.  The
 * script places text/rodata/data/bss contiguously starting there, and
 * carves out the boot stack and the kernel heap from the remaining RAM.
 *
 * This file is run through the C preprocessor (gcc -E -P) at build
 * time.  CONFIG_* macros are injected via -imacros autoconf.h, so the
 * script can use #include / #ifdef / CONFIG_* directly.
 */

#include <generated/autoconf.h>

OUTPUT_ARCH("riscv")
ENTRY(_boot)

MEMORY
{
    RAM (rwx) : ORIGIN = 0x80000000, LENGTH = 128M
}

SECTIONS
{
    . = 0x80000000;

    .text : {
        KEEP(*(.text.boot))
        *(.text .text.*)
        PROVIDE(etext = .);
    } > RAM

    .rodata : ALIGN(16) {
        *(.srodata .srodata.*)
        *(.rodata .rodata.*)
    } > RAM

    .data : ALIGN(16) {
        . = ALIGN(16);
        __global_pointer$ = . + 0x800;
        __eas_shell_cmd_start__ = .;
        KEEP(*(SORT(.eas.shell.cmd.*)))
        __eas_shell_cmd_end__ = .;
        *(.sdata .sdata.*)
        *(.data .data.*)
    } > RAM

    .bss (NOLOAD) : ALIGN(16) {
        __bss_start__ = .;
        *(.sbss .sbss.*)
        *(.bss .bss.*)
        *(COMMON)
        __bss_end__ = .;
    } > RAM

    /* Boot / ISR stack, then the heap fills the rest of RAM. */
    . = ALIGN(16);
    __stack_bottom__ = .;
    . += CONFIG_EAS_ISR_STACK_SIZE;
    __stack_top__ = .;

    . = ALIGN(16);
    __heap_start__ = .;
    __heap_end__   = ORIGIN(RAM) + LENGTH(RAM);

    PROVIDE(end = .);
}
