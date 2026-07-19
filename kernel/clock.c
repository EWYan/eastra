/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Kernel clock implementation
 *
 * Minimal monotonic tick counter.  The board timer ISR calls
 * eas_tick_inc(); user code reads via eas_tick_get().
 *
 * The counter is a plain volatile; on a single-hart system the only
 * writers are the timer ISR and the only readers are thread context,
 * so no atomic primitive is needed.  When SMP arrives this will need
 * an atomic or per-cpu accounting.
 */

#include <eas/clock.h>
#include "include/kclock.h"

static volatile eas_tick_t g_tick_count;

void eas_tick_inc(eas_tick_t ticks)
{
    g_tick_count += ticks;
}

eas_tick_t eas_tick_get(void)
{
    return g_tick_count;
}
