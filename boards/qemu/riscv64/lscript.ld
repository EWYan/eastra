/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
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
    RAM (rwxa) : ORIGIN = CONFIG_RAM_BASE, LENGTH = CONFIG_RAM_SIZE
}

/* Split the single physical RAM into two program headers so that no
 * LOAD segment carries both write and execute permission (which ld
 * warns about).  text+rodata go into a read+execute PT_LOAD, data+bss
 * into a read+write PT_LOAD.  On bare-metal M-mode there is no MMU,
 * so both are still backed by the same physical RAM; this only
 * affects the ELF program headers, not the runtime mapping. */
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
        *(.srodata .srodata.*)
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
        __global_pointer$ = . + 0x800;
        __eas_shell_cmd_start__ = .;
        KEEP(*(SORT(.eas.shell.cmd.*)))
        __eas_shell_cmd_end__ = .;
        *(.sdata .sdata.*)
        *(.data .data.*)
    } > RAM :data

    .bss (NOLOAD) : ALIGN(16) {
        __bss_start__ = .;
        *(.sbss .sbss.*)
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
