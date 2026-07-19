/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap statistics and integrity validation
 */

#include <eas/config.h>
#include "heap_internal.h"

int eas_heap_info_get(struct eas_heap *heap, struct eas_heap_info *info)
{
    if (heap == NULL || info == NULL)
        return -EINVAL;

    eas_heap_lock(heap);

#if CONFIG_EAS_HEAP_STATS
    info->total    = heap->total;
    info->used     = heap->used;
    info->max_used = heap->max_used;
    info->free     = (heap->total > heap->used) ?
                        heap->total - heap->used : 0;
    info->nalloc   = heap->nalloc;
#else
    info->total = 0;
    info->used = 0;
    info->max_used = 0;
    info->free = 0;
    info->nalloc = 0;
#endif

    /* Count free chunks by walking all buckets. */
    size_t nfree = 0;
    for (unsigned int i = 0; i < EAS_HEAP_NBUCKETS; i++) {
        struct eas_heap_freenode *sent = &heap->buckets[i];
        for (struct eas_heap_freenode *cur = sent->next; cur != sent;
             cur = cur->next)
            nfree++;
    }
    info->nfree = nfree;

    eas_heap_unlock(heap);
    return 0;
}

bool eas_heap_validate(struct eas_heap *heap)
{
    if (heap == NULL)
        return false;

#if !CONFIG_EAS_HEAP_VALIDATE
    return true;
#else
    eas_heap_lock(heap);

    /* Walk each region chunk-by-chunk from start to tail sentinel,
     * checking that size/preceding fields are consistent. */
    for (int r = 0; r < heap->nregions; r++) {
        struct eas_heap_allocnode *node = heap->regions[r].start;
        struct eas_heap_allocnode *prev = NULL;
        size_t prev_size = 0;

        while (node != NULL) {
            size_t sz = EAS_HEAP_NODE_SIZE(node);

            /* Size must be aligned and >= header (or min chunk for free). */
            if (sz < EAS_HEAP_HDR_SIZE)
                goto fail;
            if ((sz & EAS_HEAP_ALIGN_MASK) != 0)
                goto fail;

            /* `preceding` must match the previous chunk's size. */
            if (prev == NULL) {
                if (EAS_HEAP_NODE_PREV(node) != 0)
                    goto fail;
            } else {
                if (EAS_HEAP_NODE_PREV(node) != prev_size)
                    goto fail;
                /* PREVFREE bit must match prev's allocated state. */
                if (EAS_HEAP_PREV_IS_FREE(node) != EAS_HEAP_NODE_IS_FREE(prev))
                    goto fail;
            }

            prev = node;
            prev_size = sz;
            node = eas_heap_phys_next(heap, node);
        }
    }

    eas_heap_unlock(heap);
    return true;

fail:
    eas_heap_unlock(heap);
    return false;
#endif
}
