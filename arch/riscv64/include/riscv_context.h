/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 trap frame and context-switch layout
 *
 * All context switches happen inside the trap handler: a thread
 * requests a switch with @c ecall, the trap vector spills the full
 * register set onto the thread's stack, the C handler decides the
 * next thread, and the trap vector restores registers from the next
 * thread's saved frame before @c mret.
 *
 * The saved frame on a thread's stack, growing down from the top, is:
 *
 *   high addr  +-------------------+
 *   (top)      | ra                |  caller-saved
 *              | t0                |
 *              | ...               |
 *              | t6                |
 *              | a0                |
 *              | ...               |
 *              | a7                |  (16 caller-saved regs)
 *              | s0                |  callee-saved
 *              | ...               |
 *              | s11               |  (12 callee-saved regs)
 *              | mepc              |  (return PC for mret)
 *              | mstatus           |  (return status for mret)
 *   low addr   +-------------------+  <- sp saved in thread->sp
 *
 * The initial frame of a freshly-created thread is laid out the same
 * way so the first trap-restore path (entered via arch_syscall_start)
 * works without special cases: @c mepc points at the entry trampoline,
 * @c s0 carries the entry function pointer, and @c s1 carries the
 * user argument.
 */

#ifndef EAS_ARCH_RISCV64_CONTEXT_H
#define EAS_ARCH_RISCV64_CONTEXT_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
#include <eas/thread.h>
#endif

/* Number of caller-saved registers spilled: ra + t0..t6 + a0..a7 = 16 */
#define EAS_RV_NCALLER  16
/* Number of callee-saved registers spilled: s0..s11 = 12 */
#define EAS_RV_NCALLEE  12
#define EAS_RV_REGSZ    8

/* Offsets within the trap frame (bytes from the low end of the frame). */
/* mstatus and mepc sit at the bottom (lowest addresses). */
#define EAS_RV_TF_MSTATUS  0
#define EAS_RV_TF_MEPC      8
#define EAS_RV_TF_S0        16
#define EAS_RV_TF_S1        24
#define EAS_RV_TF_S2        32
#define EAS_RV_TF_S3        40
#define EAS_RV_TF_S4        48
#define EAS_RV_TF_S5        56
#define EAS_RV_TF_S6        64
#define EAS_RV_TF_S7        72
#define EAS_RV_TF_S8        80
#define EAS_RV_TF_S9        88
#define EAS_RV_TF_S10       96
#define EAS_RV_TF_S11       104
#define EAS_RV_TF_RA        112
#define EAS_RV_TF_T0        120
#define EAS_RV_TF_T1        128
#define EAS_RV_TF_T2        136
#define EAS_RV_TF_T3        144
#define EAS_RV_TF_T4        152
#define EAS_RV_TF_T5        160
#define EAS_RV_TF_T6        168
#define EAS_RV_TF_A0        176
#define EAS_RV_TF_A1        184
#define EAS_RV_TF_A2        192
#define EAS_RV_TF_A3        200
#define EAS_RV_TF_A4        208
#define EAS_RV_TF_A5        216
#define EAS_RV_TF_A6        224
#define EAS_RV_TF_A7        232

/* Total trap frame size: 2 (mstatus+mepc) + 12 callee + 16 caller = 30 regs */
#define EAS_RV_TF_SIZE  (30 * EAS_RV_REGSZ)   /* 240 bytes */

/* Byte offset of the sp field within struct eas_thread, used by the
 * assembly trap handler to load/store the saved stack pointer.
 * Must match offsetof(struct eas_thread, sp) -- verified by a
 * _Static_assert in the C section below. */
#define EAS_THREAD_SP_OFFSET  40

#ifndef __ASSEMBLER__

_Static_assert(offsetof(struct eas_thread, sp) < sizeof(struct eas_thread),
               "struct eas_thread missing sp field");

#define EAS_THREAD_SP_OFFSET_EXPECTED  40
_Static_assert(offsetof(struct eas_thread, sp) == EAS_THREAD_SP_OFFSET_EXPECTED,
               "eas_thread.sp offset changed -- update trap_vector.S");

/**
 * @brief Entry trampoline called by the first context restore.
 *
 * The initial frame's @c mepc points here; @c s0 carries the entry
 * function pointer and @c s1 carries the user argument.  Forwards to
 * the real entry and loops forever if it returns.
 */
void riscv_thread_entry_trampoline(void);

#endif /* __ASSEMBLER__ */

#endif /* EAS_ARCH_RISCV64_CONTEXT_H */

