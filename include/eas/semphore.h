/*
 * Copyright (c) 2026 eastra contributors
 */

#ifndef EAS_SEMAPHORE_H
#define EAS_SEMAPHORE_H

#include <eas/clock.h>
#include <eas/mlist.h>
#include <errno.h>

#ifdef __cplusplus
extern "C" {
#endif

#define EAS_SEM_NO_WAIT      ((eas_tick_t)0)
#define EAS_SEM_WAIT_FOREVER ((eas_tick_t)-1)

struct eas_sem {
    struct eas_mlist waiters;
    unsigned int count;
    unsigned int limit;
};

int eas_sem_init(struct eas_sem *sem,
                 unsigned int initial_count,
                 unsigned int limit);

int eas_sem_take(struct eas_sem *sem, eas_tick_t timeout);

int eas_sem_give(struct eas_sem *sem);

int eas_sem_give_all(struct eas_sem *sem);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SEMAPHORE_H */