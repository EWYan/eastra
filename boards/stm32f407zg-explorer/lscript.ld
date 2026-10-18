/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief ALIENTEK Explorer STM32F407ZGT6 linker script
 *
 * Cortex-M memory layout: the vector table heads the flash (aliased
 * at 0x0 for the reset fetch), .data carries a load image in flash
 * that head.S copies into SRAM, the ISR stack tops the internal
 * RAM, the kernel heap lives in the CCM, and large DMA buffers can
 * be placed in the external FSMC SRAM through the .ext_ram section.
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
    /* 112 KiB SRAM1 + 16 KiB SRAM2, contiguous. */
    RAM   (rwx) : ORIGIN = CONFIG_RAM_BASE, LENGTH = CONFIG_RAM_SIZE
    /* 64 KiB CCM: core-only (the DMA controllers cannot reach
     * it), so it hosts CPU-only data -- the kernel heap lives
     * here entirely, freeing the internal-RAM leftover for
     * static data. */
    CCM   (rwx) : ORIGIN = 0x10000000, LENGTH = 64K
    /* 1 MiB external SRAM behind FSMC NE3.  NOLOAD sections
     * only: the controller is configured by board bring-up, long
     * after .data/.bss initialization, so nothing here may need
     * boot-time initialization.  Buffers land via
     * __attribute__((section(".ext_ram"))). */
    EXT_SRAM (rw) : ORIGIN = 0x68000000, LENGTH = 1M
}

PHDRS
{
    text PT_LOAD FLAGS(5);   /* R + X */
    data PT_LOAD FLAGS(6);   /* R + W, internal RAM */
    /* CCM and the external SRAM sit at addresses disjoint from the
     * internal RAM, so they cannot share the data segment: newer
     * binutils reject a PT_LOAD whose sections are not contiguous
     * ("section `.isr_stack' can't be allocated in segment 2").
     * Both are NOLOAD, so the segments carry no file image. */
    ccm  PT_LOAD FLAGS(6);   /* R + W, CCM (NOLOAD) */
    ext  PT_LOAD FLAGS(6);   /* R + W, external SRAM (NOLOAD) */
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
    .eas_init : ALIGN(4) {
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
    .eas_init_orphan : ALIGN(4) {
        KEEP(*(SORT(.eas.init.*)))
    } > FLASH :text
    ASSERT(SIZEOF(.eas_init_orphan) == 0,
           "EAS_SYS_INIT: undefined init level")

    /* Shell command table must not be collected away.  The
     * section ends 8-aligned: .bss's first input can carry an
     * 8-byte alignment, and any slack between the two output
     * sections would fall outside every section -- ld then
     * considers .bss non-contiguous with the :data segment and
     * drops it from the program header (with a load warning). */
    .data : ALIGN(4) {
        _sdata = .;
        __eas_shell_cmd_start__ = .;
        KEEP(*(SORT(.eas.shell.cmd.*)))
        __eas_shell_cmd_end__ = .;
        *(.data .data.*)
        . = ALIGN(8);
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

    /* .bss growth eats the internal RAM budget: without a check a
     * few hundred bytes of new static data can silently push past
     * the end of RAM and the first write there faults before the
     * boot banner can print.  Fail the LINK, not the boot. */
    ASSERT(__bss_end__ <= (ORIGIN(RAM) + LENGTH(RAM)),
           ".bss exceeds internal RAM")

    .isr_stack (NOLOAD) : ALIGN(8)
    {
        __isr_stack_bottom__ = .;
        . += CONFIG_ISR_STACK_SIZE;   
        __isr_stack_top__ = .;
        . = ALIGN(8);
        __heap_start__ = .;
    } > CCM :ccm

    __heap_end__   = ORIGIN(CCM) + LENGTH(CCM);

    ASSERT(__heap_start__ < __heap_end__, "ISR stack consumes the whole CCM")

    /* External SRAM: buffers placed via section(".ext_ram").
     * Reserved, never initialized (NOLOAD). */
    .ext_ram (NOLOAD) : ALIGN(4) {
        __ext_ram_start__ = .;
        KEEP(*(.ext_ram))
        . = ALIGN(4);
        __ext_ram_end__ = .;
    } > EXT_SRAM :ext

    /DISCARD/ : { *(.note.GNU-stack) }
}
