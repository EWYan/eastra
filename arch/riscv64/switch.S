/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief RISC-V64 context switch (obsolete)
 *
 * Context switching is now performed inside the trap handler
 * (trap_vector.S) on receipt of an @c ecall syscall.  This file is
 * kept empty so the build system still lists it; the old direct-call
 * arch_switch_context() / arch_start_first_thread() routines have been
 * removed.
 *
 * See:
 *   - arch_syscall_yield() / arch_syscall_start()  -- user-side ecall stubs
 *   - boards/qemu_riscv64/trap_vector.S            -- trap-side switch
 *   - boards/qemu_riscv64/trap.c                   -- syscall dispatch
 */

    .section .note.GNU-stack,"",@progbits
