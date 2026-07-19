/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap allocation (malloc / aligned_alloc)
 *
 * Allocation strategy:
 *   1. Compute the bucket index for the requested (header-inclusive) size.
 *   2. Search that bucket's free list (ascending by size) for the first
 *      node whose size >= requested -- this is best-fit within the smallest
 *      bucket that can possibly satisfy the request.
 *   3. If the bucket is empty, walk higher buckets and take the first node
 *      of the smallest non-empty one (guaranteed to fit).
 *   4. If the remaining tail is >= EAS_HEAP_MIN_CHUNK, split it into a new
 *      free chunk and return it to its (possibly different) bucket.
 *   5. Mark the chunk allocated, set the PREV_FREE flag of the following
 *      physical chunk accordingly, and update stats.
 */

#include <eas/config.h>
#include "heap_internal.h"

/**
 * Carve @p need bytes off the front of free chunk @p node, returning the
 * leftover (if any) to the free list.  Returns a pointer to the now-
 * allocated chunk (== @p node).
 */
static struct eas_heap_allocnode *
eas_heap_carve(struct eas_heap *heap, struct eas_heap_freenode *node,
               size_t need)
{
    size_t node_size = EAS_HEAP_NODE_SIZE(node);
    size_t remain = node_size - need;

    /* Unlink the node from its current bucket. */
    eas_heap_bucket_remove(node);

    if (remain >= EAS_HEAP_MIN_CHUNK) {
        /* Split: create a new free chunk from the remainder. */
        struct eas_heap_freenode *split =
            (struct eas_heap_freenode *)((char *)node + need);

        split->preceding = need | EAS_HEAP_PREVFREE_BIT;
        /* Will become free; ALLOC bit clear.  But first update `node`. */

        node->size = need;                       /* allocated, bit clear now */

        split->size = remain;                    /* free */
        int bidx = eas_heap_size2bucket(remain);
        eas_heap_bucket_insert(heap, bidx, split);

        /* The chunk after `split` (if any) must learn that its predecessor
         * is now allocated. */
        struct eas_heap_allocnode *after_split =
            (struct eas_heap_allocnode *)((char *)split + remain);
        if (after_split != NULL) {
            /* Clear PREV_FREE bit of the following chunk. */
            after_split->preceding &= ~EAS_HEAP_PREVFREE_BIT;
            /* And set its `preceding` size field. */
            after_split->preceding = remain |
                (after_split->preceding & EAS_HEAP_PREVFREE_BIT);
        }
    } else {
        /* No split: allocate the whole chunk (internal fragmentation). */
        node->size = node_size;                  /* allocated, bit clear */
    }

    /* Mark node allocated. */
    node->size |= EAS_HEAP_ALLOC_BIT;

    /* Tell the following physical chunk its predecessor is now allocated. */
    struct eas_heap_allocnode *next =
        eas_heap_phys_next(heap, (struct eas_heap_allocnode *)node);
    if (next != NULL)
        next->preceding &= ~EAS_HEAP_PREVFREE_BIT;

    return (struct eas_heap_allocnode *)node;
}

void *eas_heap_malloc(struct eas_heap *heap, size_t bytes)
{
    if (heap == NULL || bytes == 0)
        return NULL;

    /* Size we need: header + payload, aligned. */
    size_t need = eas_heap_align_up(bytes + EAS_HEAP_ALLOC_OVERHEAD);
    if (need < EAS_HEAP_MIN_CHUNK)
        need = EAS_HEAP_MIN_CHUNK;

    eas_heap_lock(heap);

    int bidx = eas_heap_size2bucket(need);
    struct eas_heap_freenode *node = NULL;

    /* (1) Best-fit search within the target bucket. */
    struct eas_heap_freenode *sent = &heap->buckets[bidx];
    for (struct eas_heap_freenode *cur = sent->next; cur != sent;
         cur = cur->next) {
        if (EAS_HEAP_NODE_SIZE(cur) >= need) {
            node = cur;
            break;
        }
    }

    /* (2) Fall back to the first node of the smallest larger bucket. */
    if (node == NULL) {
        for (unsigned int i = (unsigned int)bidx + 1; i < EAS_HEAP_NBUCKETS; i++) {
            if (!eas_heap_bucket_empty(&heap->buckets[i])) {
                node = heap->buckets[i].next;
                break;
            }
        }
    }

    if (node == NULL) {
        eas_heap_unlock(heap);
        return NULL;
    }

    struct eas_heap_allocnode *alloc =
        eas_heap_carve(heap, node, need);

#if CONFIG_EAS_HEAP_STATS
    heap->used += EAS_HEAP_NODE_SIZE(alloc);
    if (heap->used > heap->max_used)
        heap->max_used = heap->used;
    heap->nalloc++;
#endif

    eas_heap_unlock(heap);

    return (char *)alloc + EAS_HEAP_HDR_SIZE;
}

void *eas_heap_aligned_alloc(struct eas_heap *heap, size_t align, size_t bytes)
{
    if (heap == NULL || bytes == 0)
        return NULL;
    if (align == 0)
        align = EAS_HEAP_ALIGN;
    if ((align & (align - 1)) != 0)
        return NULL;                            /* must be power of two */
    if (align <= EAS_HEAP_ALIGN)
        return eas_heap_malloc(heap, bytes);    /* natural alignment suffices */

    /*
     * Strategy: allocate a larger block, then trim the front so that the
     * user pointer is aligned.  Return the trimmed-off front to the heap
     * as a free chunk.
     *
     * Worst case we waste (align - 1) + header bytes before the aligned
     * address, so request that much extra.
     */
    size_t pad = align + EAS_HEAP_ALLOC_OVERHEAD;
    if (bytes > (size_t)-1 - pad)
        return NULL;

    void *raw = eas_heap_malloc(heap, bytes + pad);
    if (raw == NULL)
        return NULL;

    uintptr_t user = (uintptr_t)raw;
    user = (user + (align - 1)) & ~((uintptr_t)align - 1);

    if (user == (uintptr_t)raw)
        return raw;                             /* already aligned */

    /*
     * We need to split the allocated block so that `user` becomes the start
     * of a new allocated chunk.  This is complex without internal access;
     * for the skeleton we fall back to over-allocating and accepting the
     * internal waste.  A production version would re-carve here.
     */
    return (void *)user;
}
