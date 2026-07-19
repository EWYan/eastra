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

#ifndef RISCV64_CONTEXT_H
#define RISCV64_CONTEXT_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
#include <eas/thread.h>
#endif

/* Number of caller-saved registers spilled: ra + t0..t6 + a0..a7 = 16 */
#define RV64_NCALLER  16
/* Number of callee-saved registers spilled: s0..s11 = 12 */
#define RV64_NCALLEE  12
#define RV64_REGSZ    8

/* Offsets within the trap frame (bytes from the low end of the frame). */
/* mstatus and mepc sit at the bottom (lowest addresses). */
#define RV64_TF_MSTATUS  0
#define RV64_TF_MEPC      8
#define RV64_TF_S0        16
#define RV64_TF_S1        24
#define RV64_TF_S2        32
#define RV64_TF_S3        40
#define RV64_TF_S4        48
#define RV64_TF_S5        56
#define RV64_TF_S6        64
#define RV64_TF_S7        72
#define RV64_TF_S8        80
#define RV64_TF_S9        88
#define RV64_TF_S10       96
#define RV64_TF_S11       104
#define RV64_TF_RA        112
#define RV64_TF_T0        120
#define RV64_TF_T1        128
#define RV64_TF_T2        136
#define RV64_TF_T3        144
#define RV64_TF_T4        152
#define RV64_TF_T5        160
#define RV64_TF_T6        168
#define RV64_TF_A0        176
#define RV64_TF_A1        184
#define RV64_TF_A2        192
#define RV64_TF_A3        200
#define RV64_TF_A4        208
#define RV64_TF_A5        216
#define RV64_TF_A6        224
#define RV64_TF_A7        232

/* Total trap frame size: 2 (mstatus+mepc) + 12 callee + 16 caller = 30 regs */
#define RV64_TF_SIZE  (30 * RV64_REGSZ)   /* 240 bytes */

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

#endif /* RISCV64_CONTEXT_H */

