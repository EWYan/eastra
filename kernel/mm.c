/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Default-heap allocation front-end
 *
 * Implements the @c eas_malloc family declared in <eas/mm.h>.  Each
 * entry point resolves the current default heap, takes a flat IRQ
 * critical section, and forwards to the corresponding @c eas_heap_*
 * primitive.  See the header for the threading/ISR contract.
 */

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include <eas/arch.h>
#include <eas/heap.h>
#include <eas/mm.h>
#include "../../lib/heap/heap_internal.h"

static struct eas_heap g_default_heap;
static bool            g_default_ready;

int eas_malloc_init(void *start, size_t size)
{
    int ret = eas_heap_init(&g_default_heap);
    if (ret != 0)
        return ret;

    ret = eas_heap_add_region(&g_default_heap, start, size);
    if (ret != 0)
        return ret;

    g_default_ready = true;
    return 0;
}

void *eas_malloc(size_t bytes)
{
    if (!g_default_ready)
        return NULL;

    unsigned int key = arch_irq_lock();
    void *p = eas_heap_malloc(&g_default_heap, bytes);
    arch_irq_restore(key);
    return p;
}

void *eas_aligned_alloc(size_t align, size_t bytes)
{
    if (!g_default_ready)
        return NULL;

    unsigned int key = arch_irq_lock();
    void *p = eas_heap_aligned_alloc(&g_default_heap, align, bytes);
    arch_irq_restore(key);
    return p;
}

void *eas_calloc(size_t n, size_t size)
{
    if (!g_default_ready || n == 0 || size == 0)
        return NULL;
    if (n > (size_t)-1 / size)
        return NULL;

    size_t bytes = n * size;

    unsigned int key = arch_irq_lock();
    void *p = eas_heap_malloc(&g_default_heap, bytes);
    arch_irq_restore(key);

    if (p != NULL)
        memset(p, 0, bytes);
    return p;
}

void *eas_realloc(void *ptr, size_t bytes)
{
    if (!g_default_ready)
        return NULL;

    /*
     * eas_heap_realloc() handles ptr==NULL and bytes==0 internally and
     * its fallback path re-enters eas_heap_malloc/free.  The eas_heap_*
     * layer is lock-free by contract (see <eas/heap.h>), so this single
     * outer IRQ lock covers the whole call tree -- including the nested
     * eas_heap_* calls -- which is exactly what makes the re-entrancy
     * safe.  If the heap ever grows an internal lock it must be a
     * re-entrant one or this path deadlocks.
     */
    unsigned int key = arch_irq_lock();
    void *p = eas_heap_realloc(&g_default_heap, ptr, bytes);
    arch_irq_restore(key);
    return p;
}

void eas_free(void *ptr)
{
    if (!g_default_ready || ptr == NULL)
        return;

    unsigned int key = arch_irq_lock();
    eas_heap_free(&g_default_heap, ptr);
    arch_irq_restore(key);
}

int eas_malloc_info(struct eas_heap_info *info)
{
    if (info == NULL || !g_default_ready)
        return -EINVAL;
    return eas_heap_info_get(&g_default_heap, info);
}
