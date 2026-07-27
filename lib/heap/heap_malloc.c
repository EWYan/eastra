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
eas_heap_carve(struct eas_heap_impl *impl, struct eas_heap_freenode *node,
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
        eas_heap_bucket_insert(impl, bidx, split);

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
        eas_heap_phys_next(impl, (struct eas_heap_allocnode *)node);
    if (next != NULL)
        next->preceding &= ~EAS_HEAP_PREVFREE_BIT;

    return (struct eas_heap_allocnode *)node;
}

void *eas_heap_malloc(struct eas_heap *heap, size_t bytes)
{
    if (heap == NULL || heap->impl == NULL || bytes == 0)
        return NULL;
    struct eas_heap_impl *impl = heap->impl;

    /* Size we need: header + payload, aligned. */
    size_t need = eas_heap_align_up(bytes + EAS_HEAP_ALLOC_OVERHEAD);
    if (need < EAS_HEAP_MIN_CHUNK)
        need = EAS_HEAP_MIN_CHUNK;

    int bidx = eas_heap_size2bucket(need);
    struct eas_heap_freenode *node = NULL;

    /* (1) Best-fit search within the target bucket. */
    struct eas_heap_freenode *sent = &impl->buckets[bidx];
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
            if (!eas_heap_bucket_empty(&impl->buckets[i])) {
                node = impl->buckets[i].next;
                break;
            }
        }
    }

    if (node == NULL) {
        return NULL;
    }

    struct eas_heap_allocnode *alloc =
        eas_heap_carve(impl, node, need);

#if CONFIG_EAS_HEAP_STATS
    impl->used += EAS_HEAP_NODE_SIZE(alloc);
    if (impl->used > impl->max_used)
        impl->max_used = impl->used;
    impl->nalloc++;
#endif

    return (char *)alloc + EAS_HEAP_HDR_SIZE;
}

void *eas_heap_aligned_alloc(struct eas_heap *heap, size_t align, size_t bytes)
{
    if (heap == NULL || heap->impl == NULL || bytes == 0)
        return NULL;
    struct eas_heap_impl *impl = heap->impl;

    if (align == 0)
        align = EAS_HEAP_ALIGN;
    if ((align & (align - 1)) != 0)
        return NULL;                            /* must be power of two */
    if (align <= EAS_HEAP_ALIGN)
        return eas_heap_malloc(heap, bytes);    /* natural alignment suffices */

    /*
     * Over-allocate so the aligned user pointer can be carved out as
     * the tail of the block, leaving the leading slack as a free chunk
     * to return to the heap.  Two slack sources must be covered:
     *
     *   - alignment padding before the user pointer, up to (align - 1);
     *     if that padding is smaller than EAS_HEAP_MIN_CHUNK we bump
     *     the user to the next align boundary, adding another `align`.
     *   - the per-chunk header that precedes the user pointer.
     *
     * EAS_HEAP_MIN_CHUNK on top guarantees both the front free chunk
     * and the tail allocated chunk stay >= MIN_CHUNK.
     */
    size_t pad = align + EAS_HEAP_MIN_CHUNK + EAS_HEAP_ALLOC_OVERHEAD;
    if (bytes > (size_t)-1 - pad)
        return NULL;

    void *raw = eas_heap_malloc(heap, bytes + pad);
    if (raw == NULL)
        return NULL;

    uintptr_t user = (uintptr_t)raw;
    user = (user + (align - 1)) & ~((uintptr_t)align - 1);

    if ((void *)user == raw)
        return raw;                             /* already aligned */

    struct eas_heap_allocnode *orig_hdr =
        (struct eas_heap_allocnode *)((char *)raw - EAS_HEAP_HDR_SIZE);
    size_t orig_size = EAS_HEAP_NODE_SIZE(orig_hdr);

    size_t front_size = (size_t)((char *)user - (char *)raw);
    if (front_size < EAS_HEAP_MIN_CHUNK) {
        /* Leading slack too small for a standalone free chunk; advance
         * to the next aligned boundary so the front chunk is valid. */
        user       += align;
        front_size  = (size_t)((char *)user - (char *)raw);
    }

    struct eas_heap_allocnode *new_hdr =
        (struct eas_heap_allocnode *)((char *)user - EAS_HEAP_HDR_SIZE);
    size_t new_size = orig_size - front_size;

    /* Front chunk: becomes free, keeps its original `preceding`. */
    orig_hdr->size = front_size;                /* ALLOC bit clear */

    /* Tail chunk: allocated, its physical predecessor (front) is free. */
    new_hdr->preceding = front_size | EAS_HEAP_PREVFREE_BIT;
    new_hdr->size      = new_size | EAS_HEAP_ALLOC_BIT;

    /* The chunk physically after the block learns its new predecessor
     * size (new_size); PREVFREE stays clear because new_hdr is allocated.
     * `after` is either a real chunk or the region tail sentinel -- both
     * are valid allocnodes, so a raw pointer write is safe (mirrors
     * eas_heap_carve's split-tail update). */
    struct eas_heap_allocnode *after =
        (struct eas_heap_allocnode *)((char *)new_hdr + new_size);
    after->preceding = new_size | (after->preceding & EAS_HEAP_PREVFREE_BIT);

    /* Return the front slack to the free list.  Coalescing with the
     * front chunk's physical predecessor is deferred to a later free
     * of that neighbour (or of new_hdr); bounded temporary fragmentation. */
    int bidx = eas_heap_size2bucket(front_size);
    eas_heap_bucket_insert(impl, bidx,
                           (struct eas_heap_freenode *)orig_hdr);

#if CONFIG_EAS_HEAP_STATS
    /* eas_heap_malloc counted orig_size as used; the front slack is now
     * free, so adjust.  nalloc is unchanged: one live allocation (new). */
    impl->used -= front_size;
#endif

    return (void *)user;
}
