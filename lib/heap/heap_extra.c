/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap convenience APIs: calloc, realloc, usable_size
 */

#include <eas/config.h>
#include "heap_internal.h"

void *eas_heap_calloc(struct eas_heap *heap, size_t n, size_t size)
{
    if (heap == NULL || n == 0 || size == 0)
        return NULL;

    /* Overflow check. */
    if (n > (size_t)-1 / size)
        return NULL;

    size_t bytes = n * size;
    void *p = eas_heap_malloc(heap, bytes);
    if (p != NULL)
        memset(p, 0, bytes);
    return p;
}

void *eas_heap_realloc(struct eas_heap *heap, void *ptr, size_t bytes)
{
    if (heap == NULL || heap->impl == NULL)
        return NULL;
    struct eas_heap_impl *impl = heap->impl;

    /* realloc(NULL, n) == malloc(n). */
    if (ptr == NULL)
        return eas_heap_malloc(heap, bytes);

    /* realloc(p, 0) == free(p). */
    if (bytes == 0) {
        eas_heap_free(heap, ptr);
        return NULL;
    }

    struct eas_heap_allocnode *hdr =
        (struct eas_heap_allocnode *)((char *)ptr - EAS_HEAP_HDR_SIZE);

    if (!eas_heap_addr_in_region(impl, hdr))
        return NULL;

    size_t old_usable = EAS_HEAP_NODE_SIZE(hdr) - EAS_HEAP_HDR_SIZE;

    /* Shrink in place if possible (keep at least a min chunk). */
    if (bytes <= old_usable) {
        /* For the skeleton we don't split on shrink; just keep it. */
        return ptr;
    }

    /* Grow: try to coalesce with the physically following free chunk. */
    struct eas_heap_allocnode *next_phys =
        eas_heap_phys_next(impl, hdr);
    size_t available = old_usable;

    if (next_phys != NULL && EAS_HEAP_NODE_IS_FREE(next_phys)) {
        available = EAS_HEAP_NODE_SIZE(hdr) + EAS_HEAP_NODE_SIZE(next_phys)
                    - EAS_HEAP_HDR_SIZE;
    }

    if (bytes <= available && next_phys != NULL &&
        EAS_HEAP_NODE_IS_FREE(next_phys)) {
        /* Absorb the following free chunk. */
        struct eas_heap_freenode *next = (struct eas_heap_freenode *)next_phys;
        eas_heap_bucket_remove(next);

        size_t merged = EAS_HEAP_NODE_SIZE(hdr) + EAS_HEAP_NODE_SIZE(next);
        hdr->size = merged | EAS_HEAP_ALLOC_BIT;

        /* Update the chunk after the merged region. */
        struct eas_heap_allocnode *after =
            eas_heap_phys_next(impl, hdr);
        if (after != NULL) {
            after->preceding &= ~EAS_HEAP_PREVFREE_BIT;
            after->preceding = merged |
                (after->preceding & EAS_HEAP_PREVFREE_BIT);
        }

#if CONFIG_EAS_HEAP_STATS
        impl->used += (merged - (old_usable + EAS_HEAP_HDR_SIZE));
        if (impl->used > impl->max_used)
            impl->max_used = impl->used;
#endif

        /* Optionally split the tail if much too large.  Skeleton: skip. */
        return ptr;
    }

    /* Fallback: allocate new, copy, free old. */
    void *p = eas_heap_malloc(heap, bytes);
    if (p == NULL)
        return NULL;
    memcpy(p, ptr, old_usable);
    eas_heap_free(heap, ptr);
    return p;
}

size_t eas_heap_usable_size(struct eas_heap *heap, void *ptr)
{
    if (heap == NULL || heap->impl == NULL || ptr == NULL)
        return 0;
    struct eas_heap_impl *impl = heap->impl;

    struct eas_heap_allocnode *hdr =
        (struct eas_heap_allocnode *)((char *)ptr - EAS_HEAP_HDR_SIZE);

    if (!eas_heap_addr_in_region(impl, hdr))
        return 0;
    if (!EAS_HEAP_NODE_IS_ALLOC(hdr))
        return 0;

    return EAS_HEAP_NODE_SIZE(hdr) - EAS_HEAP_HDR_SIZE;
}
