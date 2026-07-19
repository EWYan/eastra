/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap initialization and region registration
 */

#include <eas/config.h>
#include "heap_internal.h"

int eas_heap_init(struct eas_heap *heap)
{
    if (heap == NULL)
        return -EINVAL;

    memset(heap, 0, sizeof(*heap));

    for (unsigned int i = 0; i < EAS_HEAP_NBUCKETS; i++)
        eas_heap_bucket_init(&heap->buckets[i]);

    heap->nregions = 0;
#if CONFIG_EAS_HEAP_STATS
    heap->total = 0;
    heap->used = 0;
    heap->max_used = 0;
    heap->nalloc = 0;
#endif
    return 0;
}

int eas_heap_add_region(struct eas_heap *heap, void *start, size_t size)
{
    if (heap == NULL || start == NULL || size == 0)
        return -EINVAL;
    if (heap->nregions >= CONFIG_EAS_HEAP_MAX_REGIONS)
        return -ENOSPC;

    /* Align the start address up and the end address down. */
    uintptr_t aligned = eas_heap_align_up_ptr((uintptr_t)start);
    uintptr_t end = eas_heap_align_down((uintptr_t)start + size);

    if (end <= aligned)
        return -EINVAL;

    size_t usable = end - aligned;

    /* Need room for at least: one free chunk + tail sentinel. */
    if (usable < EAS_HEAP_MIN_CHUNK + EAS_HEAP_HDR_SIZE)
        return -EINVAL;

    int rgn = heap->nregions;

    /* First chunk: a single free chunk spanning most of the region. */
    struct eas_heap_allocnode *first =
        (struct eas_heap_allocnode *)aligned;

    /* Tail sentinel sits at the end; it is a minimal allocated chunk. */
    struct eas_heap_allocnode *tail =
        (struct eas_heap_allocnode *)(end - EAS_HEAP_HDR_SIZE);

    size_t first_size = (char *)tail - (char *)first;

    /* Set up the first (free) chunk. */
    first->preceding = 0;                       /* no physical predecessor */
    first->size = first_size;                   /* free, so no ALLOC bit */

    /* Set up the tail sentinel (allocated, min size). */
    tail->preceding = first_size | EAS_HEAP_PREVFREE_BIT;
    tail->size = EAS_HEAP_HDR_SIZE | EAS_HEAP_ALLOC_BIT;

    /* Record region boundaries. */
    heap->regions[rgn].start = first;
    heap->regions[rgn].end = tail;
    heap->nregions++;

#if CONFIG_EAS_HEAP_STATS
    heap->total += first_size;
#endif

    /* Insert the first chunk into the appropriate bucket. */
    int bidx = eas_heap_size2bucket(first_size);
    eas_heap_bucket_insert(heap, bidx, (struct eas_heap_freenode *)first);

    return 0;
}
