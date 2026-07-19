/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 context-switch frame layout
 *
 * The kernel is cooperative: a context switch happens only at explicit
 * yield points (eas_thread_yield / eas_thread_sleep), never from an
 * interrupt.  Therefore only the ABI callee-saved registers need to be
 * spilled onto the stack -- the caller-saved temporaries are already
 * live across the call site by the C ABI.
 *
 * The saved context on a thread's stack, growing down from the top, is:
 *
 *   high addr  +-------------------+
 *   (top)      | ra                |  callee-saved return address
 *              | s0  (entry ptr)   |  on initial frame: entry function
 *              | s1  (user arg)    |  on initial frame: argument
 *              | s2                |
 *              | ...               |
 *              | s11               |
 *   low addr   +-------------------+  <- sp saved in thread->sp
 *
 * For the initial frame of a freshly-created thread, @c ra is set to the
 * entry trampoline, @c s0 carries the entry function pointer, and @c s1
 * carries the user argument.  Since s0/s1 are callee-saved they are
 * restored by every arch_switch_context() / arch_start_first_thread(),
 * so the trampoline finds them without any special-case frame layout.
 *
 * Layout offsets (bytes) -- used by switch.S via the EAS_RV_CS_* macros.
 *
 *   EAS_RV_CS_RA   = 0
 *   EAS_RV_CS_S0   = 8
 *   ...
 *   EAS_RV_CS_S11  = 88
 *   EAS_RV_CS_A0   = 96   (only present on initial frame)
 *   EAS_RV_CS_SIZE = 104  (initial frame)
 */

#ifndef EAS_ARCH_RISCV64_CONTEXT_H
#define EAS_ARCH_RISCV64_CONTEXT_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#include <stddef.h>
#include <eas/thread.h>
#endif

/* Number of callee-saved registers spilled: ra + s0..s11 = 13 */
#define EAS_RV_NCALLEE  13
#define EAS_RV_REGSZ     8

/* Offsets within the callee-saved block. */
#define EAS_RV_CS_RA    0
#define EAS_RV_CS_S0    8
#define EAS_RV_CS_S1    16
#define EAS_RV_CS_S2    24
#define EAS_RV_CS_S3    32
#define EAS_RV_CS_S4    40
#define EAS_RV_CS_S5    48
#define EAS_RV_CS_S6    56
#define EAS_RV_CS_S7    64
#define EAS_RV_CS_S8    72
#define EAS_RV_CS_S9    80
#define EAS_RV_CS_S10   88
#define EAS_RV_CS_S11   96

/* Size of the callee-saved frame (13 regs).  This is the only frame
 * format -- both regular context switches and the initial frame use it. */
#define EAS_RV_CS_SIZE  (EAS_RV_NCALLEE * EAS_RV_REGSZ)

/* Byte offset of the sp field within struct eas_thread, used by the
 * assembly context switch to load/store the saved stack pointer.
 * Must match offsetof(struct eas_thread, sp) -- verified by a
 * _Static_assert in the C section below. */
#define EAS_THREAD_SP_OFFSET  40

#ifndef __ASSEMBLER__

/* Sanity: the saved sp must sit at a known offset inside eas_thread.
 * struct eas_thread::sp is the only field the asm touches; we rely on
 * the C side to load/store it.  Keep a compile-time guard so any future
 * layout change that removes `sp` is caught here. */
_Static_assert(offsetof(struct eas_thread, sp) < sizeof(struct eas_thread),
               "struct eas_thread missing sp field");

/* The assembly context switch accesses thread->sp directly via a
 * fixed offset.  We verify at compile time that the offset matches the
 * value baked into the asm (EAS_THREAD_SP_OFFSET below). */
#define EAS_THREAD_SP_OFFSET_EXPECTED  40
_Static_assert(offsetof(struct eas_thread, sp) == EAS_THREAD_SP_OFFSET_EXPECTED,
               "eas_thread.sp offset changed -- update switch.S");

/**
 * @brief Entry trampoline called by the first context restore.
 *
 * Implemented in thread.c; pulls the entry function pointer and user
 * argument off the initial frame (a0, a1) and invokes the real thread
 * entry, then loops forever if the entry returns (it should not).
 */
void riscv_thread_entry_trampoline(void);

#endif /* __ASSEMBLER__ */

#endif /* EAS_ARCH_RISCV64_CONTEXT_H */
