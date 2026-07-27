/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap free with coalescing
 *
 * Freeing a chunk:
 *   1. Locate the header immediately before the user pointer.
 *   2. Mark the chunk free (clear ALLOC bit).
 *   3. If the physically previous chunk is free (PREV_FREE bit set),
 *      coalesce: remove prev from its bucket, merge sizes, relink.
 *   4. If the physically next chunk exists and is free, coalesce: remove
 *      next from its bucket, merge sizes, relink.
 *   5. Insert the (possibly merged) result into the right bucket.
 *   6. Update the PREV_FREE bit of the chunk that physically follows the
 *      result, and set its `preceding` size.
 */

#include <eas/config.h>
#include "heap_internal.h"

/**
 * Merge free chunk @p node with its physically adjacent free neighbors.
 * Returns the merged (possibly unchanged) node pointer.
 */
static struct eas_heap_freenode *
eas_heap_coalesce(struct eas_heap_impl *impl, struct eas_heap_freenode *node)
{
    /* (a) Try to merge with the previous physical chunk. */
    if (EAS_HEAP_PREV_IS_FREE(node)) {
        struct eas_heap_freenode *prev =
            (struct eas_heap_freenode *)eas_heap_phys_prev(
                (struct eas_heap_allocnode *)node);
        if (prev != NULL) {
            eas_heap_bucket_remove(prev);

            size_t merged = EAS_HEAP_NODE_SIZE(prev) +
                            EAS_HEAP_NODE_SIZE(node);
            prev->size = merged;              /* stays free (bit clear) */
            /* `preceding` of prev is unchanged. */
            node = prev;
        }
    }

    /* (b) Try to merge with the next physical chunk. */
    struct eas_heap_allocnode *next_phys =
        eas_heap_phys_next(impl, (struct eas_heap_allocnode *)node);
    if (next_phys != NULL && EAS_HEAP_NODE_IS_FREE(next_phys)) {
        struct eas_heap_freenode *next = (struct eas_heap_freenode *)next_phys;
        eas_heap_bucket_remove(next);

        size_t merged = EAS_HEAP_NODE_SIZE(node) +
                        EAS_HEAP_NODE_SIZE(next);
        node->size = merged;                  /* stays free */
    }

    return node;
}

void eas_heap_free(struct eas_heap *heap, void *ptr)
{
    if (heap == NULL || heap->impl == NULL || ptr == NULL)
        return;
    struct eas_heap_impl *impl = heap->impl;

    /* The header sits immediately before the user pointer. */
    struct eas_heap_allocnode *hdr =
        (struct eas_heap_allocnode *)((char *)ptr - EAS_HEAP_HDR_SIZE);

#if CONFIG_EAS_HEAP_FREE_CHECK
    if (!eas_heap_addr_in_region(impl, hdr))
        return;

    if (!EAS_HEAP_NODE_IS_ALLOC(hdr))
        return;                               /* double free guard */
#endif

#if CONFIG_EAS_HEAP_STATS
    size_t freed_size = EAS_HEAP_NODE_SIZE(hdr);
    impl->used -= freed_size;
    impl->nalloc--;
#endif

    /* Mark the chunk free. */
    hdr->size &= ~EAS_HEAP_ALLOC_BIT;
    struct eas_heap_freenode *node = (struct eas_heap_freenode *)hdr;

    /* Coalesce with neighbors. */
    node = eas_heap_coalesce(impl, node);

    /* Insert the resulting free chunk into the right bucket. */
    int bidx = eas_heap_size2bucket(EAS_HEAP_NODE_SIZE(node));
    eas_heap_bucket_insert(impl, bidx, node);

    /* Tell the following physical chunk its predecessor is now free. */
    struct eas_heap_allocnode *next_phys =
        eas_heap_phys_next(impl, (struct eas_heap_allocnode *)node);
    if (next_phys != NULL) {
        next_phys->preceding |= EAS_HEAP_PREVFREE_BIT;
        /* Update the preceding-size field (keep the prevfree bit). */
        next_phys->preceding = EAS_HEAP_NODE_SIZE(node) |
                               (next_phys->preceding & EAS_HEAP_PREVFREE_BIT);
    }
}
