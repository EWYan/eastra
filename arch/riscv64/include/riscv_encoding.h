/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V CSR encoding and bit definitions
 *
 * Machine-mode register encodings used by the arch port: mstatus bits,
 * mie/mip bits, exception causes, and trap-related constants.  Values
 * follow the RISC-V privileged spec; the kernel runs in M-mode on this
 * port so the M-* encodings are the ones in active use.
 */

#ifndef EAS_ARCH_RISCV64_ENCODING_H
#define EAS_ARCH_RISCV64_ENCODING_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#endif

/* ---- mstatus bits --------------------------------------------------------*/

/* Machine-mode interrupt enable. */
#define MSTATUS_MIE     (1UL << 3)
/* Previous machine interrupt enable (restored on mret). */
#define MSTATUS_MPIE    (1UL << 7)
/* Previous privilege mode field. */
#define MSTATUS_MPP_MASK (3UL << 11)
#define MSTATUS_MPP_U   (0UL << 11)
#define MSTATUS_MPP_S   (1UL << 11)
#define MSTATUS_MPP_M   (3UL << 11)

/* Initial mstatus for a new thread: MPP=M (so mret keeps us in machine
 * mode) and MPIE=1 (so interrupts become enabled on first mret). */
#define EAS_MSTATUS_INITIAL  (MSTATUS_MPP_M | MSTATUS_MPIE)

/* ---- mie / mip bits ------------------------------------------------------*/

#define MIE_MSIE   (1UL << 3)   /* machine software interrupt */
#define MIE_MTIE   (1UL << 7)   /* machine timer interrupt */
#define MIE_MEIE   (1UL << 11)  /* machine external interrupt */

/* ---- mcause: exception codes --------------------------------------------*/

#define CAUSE_MISALIGNED_FETCH        0x0
#define CAUSE_FETCH_ACCESS            0x1
#define CAUSE_ILLEGAL_INSTRUCTION     0x2
#define CAUSE_BREAKPOINT              0x3
#define CAUSE_MISALIGNED_LOAD         0x4
#define CAUSE_LOAD_ACCESS             0x5
#define CAUSE_MISALIGNED_STORE        0x6
#define CAUSE_STORE_ACCESS            0x7
#define CAUSE_USER_ECALL              0x8
#define CAUSE_SUPERVISOR_ECALL        0xa
#define CAUSE_MACHINE_ECALL           0xb

/* mcause top bit distinguishes interrupts (1) from exceptions (0). */
#define MCAUSE_IRQ_BIT    (1UL << 63)
#define MCAUSE_CODE_MASK  (~MCAUSE_IRQ_BIT)

/* Machine interrupt cause codes (low bits of mcause when IRQ_BIT set). */
#define IRQ_M_SOFTWARE  3
#define IRQ_M_TIMER     7
#define IRQ_M_EXTERNAL  11

#endif /* EAS_ARCH_RISCV64_ENCODING_H */
