/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Heap allocator internal data structures and primitives
 *
 * Layout of a region in memory:
 *
 *   [ allocnode hdr (region0) | user data ... | allocnode hdr | ... | tail sentinel ]
 *     ^-- heapstart[region]                                                ^-- heapend[region]
 *
 * Every chunk (allocated or free) begins with a header carrying:
 *   - preceding: offset (size) of the physically previous chunk; the low bit
 *                is reused as PREV_FREE flag.
 *   - size:      this chunk's size including header; the low bit is reused
 *                as ALLOC flag.
 *
 * A free chunk additionally stores free-list linkage (prev/next) in the
 * bytes that follow the header (overlapping where user data would live),
 * so there is zero per-allocation overhead beyond the header.
 *
 * The last chunk of every region is a small allocated "tail sentinel" that
 * prevents merge operations from running past the region boundary.
 */

#ifndef EAS_KERNEL_MM_HEAP_INTERNAL_H
#define EAS_KERNEL_MM_HEAP_INTERNAL_H

#include <eas/config.h>
#include <eas/heap.h>
#include <errno.h>
#include <string.h>

/* Alignment ----------------------------------------------------------------*/

/** Natural alignment of a chunk: 2 * sizeof(void*) on 64-bit, 8 on 32-bit. */
#define EAS_HEAP_ALIGN (2U * sizeof(void *))

#define EAS_HEAP_ALIGN_MASK (EAS_HEAP_ALIGN - 1U)

static inline size_t eas_heap_align_up(size_t v)
{
    return (v + EAS_HEAP_ALIGN_MASK) & ~EAS_HEAP_ALIGN_MASK;
}

static inline size_t eas_heap_align_down(size_t v)
{
    return v & ~EAS_HEAP_ALIGN_MASK;
}

static inline uintptr_t eas_heap_align_up_ptr(uintptr_t p)
{
    return (p + EAS_HEAP_ALIGN_MASK) & ~((uintptr_t)EAS_HEAP_ALIGN_MASK);
}

/* Size classes -------------------------------------------------------------*/

/**
 * Smallest chunk including header.  Must hold a free node (header + 2 ptrs).
 * On 64-bit: sizeof(freenode) = 8+8+8+8 = 32 bytes, so MIN_SHIFT = 5.
 * On 32-bit: sizeof(freenode) = 4+4+4+4 = 16 bytes, but 32 still works.
 */
/**
 * Smallest chunk including header.  Must hold a free node (header + 2 ptrs).
 * On 64-bit: sizeof(freenode) = 8+8+8+8 = 32 bytes, so MIN_SHIFT = 5.
 * On 32-bit: sizeof(freenode) = 4+4+4+4 = 16 bytes, but 32 still works.
 */
#define EAS_HEAP_MIN_CHUNK (1UL << CONFIG_EAS_HEAP_MIN_SHIFT)

/**
 * Largest chunk that lives in a bucket.  Larger allocations scan the final
 * bucket linearly (rare).
 */
#define EAS_HEAP_MAX_CHUNK (1UL << CONFIG_EAS_HEAP_MAX_SHIFT)

/** Number of size-class buckets. */
#define EAS_HEAP_NBUCKETS (CONFIG_EAS_HEAP_MAX_SHIFT - CONFIG_EAS_HEAP_MIN_SHIFT + 1U)

/* Bit encoding in size/preceding fields ------------------------------------*/

/** Bit 0 of `size`: chunk is allocated. */
#define EAS_HEAP_ALLOC_BIT     0x1UL
/** Bit 0 of `preceding`: previous physical chunk is free. */
#define EAS_HEAP_PREVFREE_BIT  0x1UL
/** Mask of stolen bits in `size`. */
#define EAS_HEAP_SIZE_MASK     (~EAS_HEAP_ALLOC_BIT)

/** Return real size (header-inclusive) from a node pointer. */
#define EAS_HEAP_NODE_SIZE(n)   ((n)->size & EAS_HEAP_SIZE_MASK)
/** Return real preceding offset from a node pointer. */
#define EAS_HEAP_NODE_PREV(n)   ((n)->preceding & EAS_HEAP_SIZE_MASK)
/** Predicates. */
#define EAS_HEAP_NODE_IS_ALLOC(n)  (((n)->size & EAS_HEAP_ALLOC_BIT) != 0)
#define EAS_HEAP_NODE_IS_FREE(n)   (((n)->size & EAS_HEAP_ALLOC_BIT) == 0)
#define EAS_HEAP_PREV_IS_FREE(n)   (((n)->preceding & EAS_HEAP_PREVFREE_BIT) != 0)
#define EAS_HEAP_PREV_IS_ALLOC(n)  (((n)->preceding & EAS_HEAP_PREVFREE_BIT) == 0)

/* Chunk headers ------------------------------------------------------------*/

/**
 * Header preceding every chunk (allocated or free).
 * `preceding` is the size of the physically previous chunk; its low bit is
 * the PREV_FREE flag.  `size` is this chunk's size; its low bit is ALLOC.
 *
 * For an allocated chunk, this header is the only overhead.
 */
struct eas_heap_allocnode {
    size_t preceding;    /**< Prev chunk size | PREV_FREE flag */
    size_t size;         /**< This chunk size | ALLOC flag */
};

/**
 * Free chunk: header + free-list linkage stored in what would be user data.
 */
struct eas_heap_freenode {
    size_t preceding;
    size_t size;
    struct eas_heap_freenode *prev;  /**< prev in bucket (older-smaller) */
    struct eas_heap_freenode *next;  /**< next in bucket */
};

/* Compile-time sanity: a free node must fit in the minimum chunk. */
_Static_assert(sizeof(struct eas_heap_freenode) <= EAS_HEAP_MIN_CHUNK,
              "eas_heap_freenode too large for EAS_HEAP_MIN_CHUNK");
_Static_assert((EAS_HEAP_ALIGN & EAS_HEAP_ALIGN_MASK) == 0,
              "EAS_HEAP_ALIGN must be a power of two");
_Static_assert(EAS_HEAP_ALIGN >= sizeof(void *),
              "EAS_HEAP_ALIGN must be >= pointer size");

/** Header size in bytes (= 2 * sizeof(size_t)). */
#define EAS_HEAP_HDR_SIZE (sizeof(struct eas_heap_allocnode))

/**
 * Overhead of an allocation = header size minus the `preceding` field,
 * because `preceding` lives in the trailer of the previous chunk's user
 * data when the previous chunk is allocated... actually for simplicity we
 * keep both fields in every chunk; overhead is the full header.
 */
#define EAS_HEAP_ALLOC_OVERHEAD EAS_HEAP_HDR_SIZE

/* Heap descriptor ----------------------------------------------------------*/

/**
 * The heap descriptor.  Buckets hold free nodes sorted ascending by size
 * (best-fit within the smallest sufficient bucket).  Each bucket is a
 * doubly-linked list using eas_mlist_node.
 *
 * To keep insertion/removal simple, each bucket has a sentinel head node
 * (we reuse eas_mlist).  Actually we use a plain freenode pointer pair here
 * and manage linkage manually to avoid extra storage.
 *
 * Simplification: buckets are intrusive doubly-linked lists via the
 * freenode's prev/next pointers; each bucket entry points to the smallest
 * node.  We keep a sentinel-style approach: bucket[i] is a dummy freenode
 * whose .next points to the first real node (or itself if empty).
 */

struct eas_heap_region {
    struct eas_heap_allocnode *start;   /**< First chunk in this region */
    struct eas_heap_allocnode *end;     /**< Tail sentinel chunk */
};

struct eas_heap {
    /** Free-list buckets, indexed by size class.  Each is a circular
     *  doubly-linked list with a sentinel head; sentinel.head.next ==
     *  sentinel itself means empty. */
    struct eas_heap_freenode buckets[EAS_HEAP_NBUCKETS];

    /** Registered memory regions. */
    struct eas_heap_region regions[CONFIG_EAS_HEAP_MAX_REGIONS];
    int nregions;

#if CONFIG_EAS_HEAP_STATS
    /** Running stats (updated lock-free-safe under caller locking). */
    size_t total;
    size_t used;
    size_t max_used;
    size_t nalloc;
#endif
};

/* Bucket index computation -------------------------------------------------*/

/**
 * Map a chunk size to a bucket index.  Sizes < EAS_HEAP_MIN_CHUNK clamp to 0;
 * sizes >= EAS_HEAP_MAX_CHUNK clamp to the last bucket.
 */
static inline int eas_heap_size2bucket(size_t size)
{
    if (size < EAS_HEAP_MIN_CHUNK)
        return 0;
    if (size >= EAS_HEAP_MAX_CHUNK)
        return EAS_HEAP_NBUCKETS - 1;

    /* floor(log2(size)) - CONFIG_EAS_HEAP_MIN_SHIFT */
    int shift = CONFIG_EAS_HEAP_MIN_SHIFT;
    size_t v = size >> CONFIG_EAS_HEAP_MIN_SHIFT;
    while (v > 1U) {
        v >>= 1;
        shift++;
    }
    return shift - CONFIG_EAS_HEAP_MIN_SHIFT;
}

/* Bucket list primitives (circular doubly-linked via freenode.prev/next) --*/

static inline void eas_heap_bucket_init(struct eas_heap_freenode *sentinel)
{
    sentinel->prev = sentinel;
    sentinel->next = sentinel;
}

static inline bool eas_heap_bucket_empty(const struct eas_heap_freenode *sent)
{
    return sent->next == sent;
}

/** Insert @p node into bucket @p bidx keeping ascending-size order. */
static inline void eas_heap_bucket_insert(struct eas_heap *heap, int bidx,
                                          struct eas_heap_freenode *node)
{
    struct eas_heap_freenode *sent = &heap->buckets[bidx];
    struct eas_heap_freenode *cur = sent->next;

    /* find first node whose size >= node's size */
    while (cur != sent &&
           EAS_HEAP_NODE_SIZE(cur) < EAS_HEAP_NODE_SIZE(node))
        cur = cur->next;

    node->prev = cur->prev;
    node->next = cur;
    cur->prev->next = node;
    cur->prev = node;
}

/** Remove @p node from its bucket (caller ensures it's linked). */
static inline void eas_heap_bucket_remove(struct eas_heap_freenode *node)
{
    node->prev->next = node->next;
    node->next->prev = node->prev;
    node->prev = NULL;
    node->next = NULL;
}

/* Physical neighbor helpers ------------------------------------------------*/

/** Get the physically following chunk, or NULL if @p node is the tail. */
static inline struct eas_heap_allocnode *
eas_heap_phys_next(struct eas_heap *heap, struct eas_heap_allocnode *node)
{
    char *next = (char *)node + EAS_HEAP_NODE_SIZE(node);
    for (int i = 0; i < heap->nregions; i++) {
        if (next == (char *)heap->regions[i].end)
            return NULL;                 /* hit tail sentinel */
    }
    return (struct eas_heap_allocnode *)next;
}

/** Get the physically preceding chunk, or NULL if @p node is region head. */
static inline struct eas_heap_allocnode *
eas_heap_phys_prev(struct eas_heap_allocnode *node)
{
    if (EAS_HEAP_NODE_PREV(node) == 0)
        return NULL;                     /* no predecessor (region head) */
    return (struct eas_heap_allocnode *)((char *)node - EAS_HEAP_NODE_PREV(node));
}

/** Test whether @p addr falls inside any registered region. */
static inline bool eas_heap_addr_in_region(struct eas_heap *heap, void *addr)
{
    for (int i = 0; i < heap->nregions; i++) {
        if ((char *)addr >= (char *)heap->regions[i].start &&
            (char *)addr <  (char *)heap->regions[i].end)
            return true;
    }
    return false;
}

/* Locking stub ------------------------------------------------------------*/

/**
 * Heap locking is the caller's responsibility.
 * This indirection lets the kernel layer plug in a real mutex/IRQ save
 * later.  For now these are no-ops so the code is testable on a host.
 */
static inline void eas_heap_lock(struct eas_heap *heap)
{
    (void)heap;
}

static inline void eas_heap_unlock(struct eas_heap *heap)
{
    (void)heap;
}

#endif /* EAS_KERNEL_MM_HEAP_INTERNAL_H */
