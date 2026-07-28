/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Thread public API
 *
 * A thread is the unit of execution scheduled by the kernel.  All
 * threads share a single address space (no process concept yet).
 *
 * Priority convention: higher numeric value = higher priority.
 * 0 is the idle priority; user threads use 1..254; 255 is the
 * highest.
 *
 * Implemented:
 *
 *   eas_thread_create()          create and start a thread
 *   eas_sched_yield()           yield to other ready threads
 *   eas_thread_sleep()           sleep for milliseconds
 *   eas_thread_current()         get the running thread
 *   eas_thread_get_priority()    query priority
 *   eas_thread_set_priority()    change priority
 *   eas_thread_set_name()        set name
 *   eas_thread_get_name()        get name
 *   eas_thread_get_stack_base()  stack base for inspection
 *   eas_thread_get_stack_size()  stack size
 *
 * Not yet implemented (declarations kept for API completeness):
 *
 *   eas_thread_delete()          terminate and reclaim a thread
 *   eas_thread_suspend()         pause a thread
 *   eas_thread_resume()          resume a paused thread
 *   eas_thread_exit()            terminate the current thread
 */

#ifndef EAS_THREAD_H
#define EAS_THREAD_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <eas/config.h>
#include <eas/clock.h>
#include <eas/mlist.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Thread entry point signature.
 *
 *  Multiple values can be passed by bundling them into a struct.
 *
 *  @param arg  User argument (may be NULL).
 */
typedef void (*eas_thread_entry_t)(void *arg);

/** Lowest scheduling priority (0 = idle, 255 = highest). */
#define EAS_THREAD_PRIO_IDLE 0

struct eas_thread {
    uint8_t  sched_priority;
    uint8_t  init_priority;
    char     name[CONFIG_EAS_THREAD_NAME_SIZE + 1];
    void    *stack_base;
    size_t   stack_size;
    void    *sp;                    /* saved stack pointer (arch-owned) */
    eas_thread_entry_t entry;
    void    *arg;
    eas_tick_t expire_ticks;
    struct eas_mlist_node state_node;
    struct eas_mlist_node wait_node;
    struct eas_mlist mutex_list;
    uint32_t event_flags;
    uint8_t event_option;
};

/**
 * @brief Create and start a thread.
 *
 * @param storage    Caller-provided struct eas_thread storage, or NULL
 *                   to allocate from the kernel heap.
 * @param name       Optional name (may be NULL).
 * @param priority   Scheduling priority (higher = more important).
 * @param stack      Caller-allocated stack, or NULL to heap-allocate.
 * @param stack_size Stack size in bytes.
 * @param entry      Entry function.
 * @param arg        Argument passed to entry (may be NULL).
 * @return Pointer on success, NULL on failure.
 */
struct eas_thread *eas_thread_create(struct eas_thread *storage,
                                     const char *name,
                                     int priority,
                                     void *stack,
                                     size_t stack_size,
                                     eas_thread_entry_t entry,
                                     void *arg);



/**
 * @brief Get the currently running thread.
 *
 * @return Pointer to the current thread (never NULL; idle thread at worst).
 */
struct eas_thread *eas_thread_current(void);

/**
 * @brief Get a thread's priority.
 *
 * @param thread  Thread handle.
 * @return Priority (higher = more important), or -1 on error.
 */
int eas_thread_get_priority(struct eas_thread *thread);

/**
 * @brief Set a thread's priority.
 *
 * @param thread    Thread handle.
 * @param priority  New priority (higher = more important).
 */
void eas_thread_set_priority(struct eas_thread *thread, int priority);

/**
 * @brief Set a thread's human-readable name.
 *
 * @param thread  Thread handle.
 * @param name    Name string (copied internally; may be NULL to clear).
 */
void eas_thread_set_name(struct eas_thread *thread, const char *name);

/**
 * @brief Get a thread's name.
 *
 * @param thread  Thread handle.
 * @return Name string, or NULL if unnamed.
 */
const char *eas_thread_get_name(struct eas_thread *thread);

/**
 * @brief Get the base address of a thread's stack.
 *
 * @param thread  Thread handle.
 * @return Stack base address, or NULL on error.
 */
void *eas_thread_get_stack_base(struct eas_thread *thread);

/**
 * @brief Get a thread's stack size in bytes.
 *
 * @param thread  Thread handle.
 * @return Stack size, or 0 on error.
 */
size_t eas_thread_get_stack_size(struct eas_thread *thread);

/**
 * @brief Get the saved stack pointer of a thread.
 *
 * Mainly used by the architecture layer when switching context.
 *
 * @param thread  Thread handle.
 * @return Saved stack pointer.
 */
void *eas_thread_sp_get(const struct eas_thread *thread);

/**
 * @brief Set the saved stack pointer of a thread.
 *
 * Called by the architecture layer from @ref arch_stack_init to
 * record the initial stack pointer it just built.
 *
 * @param thread  Thread handle.
 * @param sp      Saved stack pointer.
 */
void eas_thread_sp_set(struct eas_thread *thread, void *sp);

/**
 * @brief Delete a thread.
 *
 * Terminates @p thread, removes it from all queues, and frees its
 * resources.  If @p thread is the current thread, a switch occurs.
 *
 * @param thread  Thread handle (may be NULL, in which case nothing happens).
 */
void eas_thread_delete(struct eas_thread *thread);

/**
 * @brief Suspend a thread.
 *
 * The thread stops running until @ref eas_thread_resume is called.
 * Suspending the current thread is allowed; a switch occurs.
 *
 * @param thread  Thread handle.
 */
void eas_thread_suspend(struct eas_thread *thread);

/**
 * @brief Resume a suspended thread.
 *
 * @param thread  Thread handle.
 */
void eas_thread_resume(struct eas_thread *thread);

/**
 * @brief Sleep for @p ms milliseconds.
 *
 * @param ms  Duration in milliseconds.
 */
void eas_thread_sleep(uint32_t ms);

/**
 * @brief Terminate the calling thread.
 *
 * @param retval  Return value (available to a future join mechanism).
 */
void eas_thread_exit(void *retval);

#ifdef __cplusplus
}
#endif

#endif /* EAS_THREAD_H */
