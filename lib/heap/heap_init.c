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

    heap->impl = NULL;
    return 0;
}

int eas_heap_add_region(struct eas_heap *heap, void *start, size_t size)
{
    if (heap == NULL || start == NULL || size == 0)
        return -EINVAL;

    /* Align the start address up and the end address down. */
    uintptr_t aligned = eas_heap_align_up_ptr((uintptr_t)start);
    uintptr_t end = eas_heap_align_down((uintptr_t)start + size);

    if (end <= aligned)
        return -EINVAL;

    size_t usable = end - aligned;

    /* Need room for at least: impl header + one free chunk + tail sentinel. */
    if (usable < sizeof(struct eas_heap_impl) +
                 EAS_HEAP_MIN_CHUNK + EAS_HEAP_HDR_SIZE)
        return -EINVAL;

    /* Carve the heap state from the head of the (first) region.  The
     * handle's impl pointer is NULL until the first region is added. */
    struct eas_heap_impl *impl = heap->impl;
    if (impl == NULL) {
        impl = (struct eas_heap_impl *)aligned;
        memset(impl, 0, sizeof(*impl));

        for (unsigned int i = 0; i < EAS_HEAP_NBUCKETS; i++)
            eas_heap_bucket_init(&impl->buckets[i]);

        impl->nregions = 0;
#if CONFIG_EAS_HEAP_STATS
        impl->total = 0;
        impl->used = 0;
        impl->max_used = 0;
        impl->nalloc = 0;
#endif
        heap->impl = impl;
        aligned += eas_heap_align_up(sizeof(struct eas_heap_impl));
    }

    if (impl->nregions >= CONFIG_EAS_HEAP_MAX_REGIONS)
        return -ENOSPC;

    usable = end - aligned;
    if (usable < EAS_HEAP_MIN_CHUNK + EAS_HEAP_HDR_SIZE)
        return -EINVAL;

    int rgn = impl->nregions;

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
    impl->regions[rgn].start = first;
    impl->regions[rgn].end = tail;
    impl->nregions++;

#if CONFIG_EAS_HEAP_STATS
    impl->total += first_size;
#endif

    /* Insert the first chunk into the appropriate bucket. */
    int bidx = eas_heap_size2bucket(first_size);
    eas_heap_bucket_insert(impl, bidx, (struct eas_heap_freenode *)first);

    return 0;
}
