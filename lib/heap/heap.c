/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 *
 * SPDX-License-Identifier: Apache-2.0
 */

/**
 * @file
 * @brief eas_heap API adapter over the TLSF engine
 *
 * One file, one job: translate the public multi-instance heap API
 * (<eas/heap.h>) onto the engine in tlsf.c.  struct eas_heap stays
 * the single opaque pointer the public header declares; the
 * concrete state (struct eas_heap_impl, region table, stats) is
 * carved from the head of the first registered region, and the
 * engine's control block follows it.  Region registration maps to
 * TLSF pools sharing one control block.
 *
 * Locking model: the engine is not thread-safe, the caller
 * serializes (the default heap takes the kernel lock around
 * eas_malloc/free in kernel/mm.c; private instances like the LVGL
 * arena are used from a single thread).
 */

#include <errno.h>
#include <string.h>

#include <eas/config.h>
#include <eas/heap.h>

#include "tlsf.h"
#include <eas/log.h>

EAS_LOG_REGISTER(heap, CONFIG_HEAP_LOG_LEVEL);

/* ---------------- instance state ------------------------------------- */

/** One registered memory pool. */
struct eas_heap_region {
	void *start; /**< Pool base (aligned, after any control data). */
	size_t size; /**< Pool size in bytes (aligned).               */
	pool_t pool; /**< Engine pool handle.                         */
};

/** Concrete state behind the opaque eas_heap handle. */
struct eas_heap_impl {
	struct eas_heap_region regions[CONFIG_HEAP_MAX_REGIONS];
	unsigned int nregions;
	tlsf_t tlsf;
#if CONFIG_HEAP_STATS
	size_t total;    /**< Sum of registered pool bytes. */
	size_t used;     /**< Sum of live payload bytes.    */
	size_t max_used; /**< Historical peak of used.      */
	size_t nalloc;   /**< Live allocation count.        */
#endif
};

static inline struct eas_heap_impl *impl_of(struct eas_heap *heap)
{
	return (struct eas_heap_impl *)heap->impl;
}

#if CONFIG_HEAP_STATS
#define HEAP_STATS_ADD(impl, payload)                    \
	do {                                             \
		(impl)->used += (payload);               \
		if ((impl)->used > (impl)->max_used)     \
			(impl)->max_used = (impl)->used; \
		(impl)->nalloc++;                        \
	} while (0)

#define HEAP_STATS_SUB(impl, payload)      \
	do {                               \
		(impl)->used -= (payload); \
		(impl)->nalloc--;          \
	} while (0)
#else
#define HEAP_STATS_ADD(impl, payload) ((void)(impl), (void)(payload))
#define HEAP_STATS_SUB(impl, payload) ((void)(impl), (void)(payload))
#endif

/* ---------------- instance setup ------------------------------------- */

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

	/* Align the window edges to the engine's alignment so the
	 * pool preconditions hold. */
	const size_t align = tlsf_align_size();
	uintptr_t base = ((uintptr_t)start + align - 1) & ~(align - 1);
	uintptr_t end = ((uintptr_t)start + size) & ~(align - 1);

	if (end <= base)
		return -EINVAL;
	size_t bytes = (size_t)(end - base);

	if (heap->impl == NULL) {
		/* First region: carve the adapter state from its head,
		 * then the engine creates its control block and the
		 * first pool after it. */
		size_t impl_bytes = (sizeof(struct eas_heap_impl) + align - 1) & ~(align - 1);
		size_t min_first =
			impl_bytes + tlsf_size() + tlsf_block_size_min() + tlsf_pool_overhead();

		if (bytes < min_first)
			return -EINVAL;

		struct eas_heap_impl *impl = (struct eas_heap_impl *)base;

		for (unsigned int i = 0; i < CONFIG_HEAP_MAX_REGIONS; i++) {
			impl->regions[i].start = NULL;
			impl->regions[i].size = 0;
			impl->regions[i].pool = NULL;
		}
		impl->nregions = 0;
		impl->tlsf = NULL;
#if CONFIG_HEAP_STATS
		impl->total = 0;
		impl->used = 0;
		impl->max_used = 0;
		impl->nalloc = 0;
#endif

		void *pool_mem = (void *)(base + impl_bytes);
		size_t pool_bytes = bytes - impl_bytes;

		impl->tlsf = tlsf_create_with_pool(pool_mem, pool_bytes);
		if (impl->tlsf == NULL)
			return -EINVAL;

		heap->impl = impl;
		impl->regions[0].start = pool_mem;
		impl->regions[0].size = pool_bytes;
		impl->regions[0].pool = tlsf_get_pool(impl->tlsf);
		impl->nregions = 1;
#if CONFIG_HEAP_STATS
		impl->total += pool_bytes;
#endif
		return 0;
	}

	struct eas_heap_impl *impl = impl_of(heap);

	if (impl->nregions >= CONFIG_HEAP_MAX_REGIONS)
		return -ENOSPC;
	if (bytes < tlsf_block_size_min() + tlsf_pool_overhead())
		return -EINVAL;

	pool_t pool = tlsf_add_pool(impl->tlsf, (void *)base, bytes);

	if (pool == NULL)
		return -EINVAL;

	impl->regions[impl->nregions].start = (void *)base;
	impl->regions[impl->nregions].size = bytes;
	impl->regions[impl->nregions].pool = pool;
	impl->nregions++;
#if CONFIG_HEAP_STATS
	impl->total += bytes;
#endif
	return 0;
}

/* ---------------- allocation ----------------------------------------- */

/* Every allocation rides tlsf_memalign(): the engine's 32-bit
 * layout is upstream's 4-byte-granularity configuration (kept
 * verbatim -- its constant triple is tightly coupled), so the
 * adapter enforces the public EAS_HEAP_ALIGN promise itself via
 * the engine's proven aligned path.  Costs at most one leading
 * trim per allocation. */
void *eas_heap_malloc(struct eas_heap *heap, size_t bytes)
{
	if (heap == NULL || heap->impl == NULL || bytes == 0)
		return NULL;

	struct eas_heap_impl *impl = impl_of(heap);
	void *p = tlsf_memalign(impl->tlsf, EAS_HEAP_ALIGN, bytes);

	if (p != NULL)
		HEAP_STATS_ADD(impl, tlsf_block_size(p));
	return p;
}

void *eas_heap_aligned_alloc(struct eas_heap *heap, size_t align, size_t bytes)
{
	if (heap == NULL || heap->impl == NULL || bytes == 0)
		return NULL;
	if (align == 0)
		align = EAS_HEAP_ALIGN;
	if ((align & (align - 1)) != 0)
		return NULL; /* must be power of two */

	struct eas_heap_impl *impl = impl_of(heap);
	void *p = tlsf_memalign(impl->tlsf, align, bytes);

	if (p != NULL)
		HEAP_STATS_ADD(impl, tlsf_block_size(p));
	return p;
}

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

void eas_heap_free(struct eas_heap *heap, void *ptr)
{
	if (heap == NULL || heap->impl == NULL || ptr == NULL)
		return;

	struct eas_heap_impl *impl = impl_of(heap);

#if CONFIG_HEAP_FREE_CHECK
	int foreign = 1;

	for (unsigned int i = 0; i < impl->nregions; i++) {
		if ((char *)ptr >= (char *)impl->regions[i].start &&
		    (char *)ptr < (char *)impl->regions[i].start + impl->regions[i].size) {
			foreign = 0;
			break;
		}
	}
	if (foreign) {
		EAS_LOG_WRN(heap, "free of foreign pointer %p ignored", ptr);
		return;
	}
#endif

	size_t freed = tlsf_free(impl->tlsf, ptr);

	if (freed != 0)
		HEAP_STATS_SUB(impl, freed);
}

void *eas_heap_realloc(struct eas_heap *heap, void *ptr, size_t bytes)
{
	if (heap == NULL || heap->impl == NULL)
		return NULL;

	/* realloc(NULL, n) == malloc(n); realloc(p, 0) == free(p). */
	if (ptr == NULL)
		return eas_heap_malloc(heap, bytes);
	if (bytes == 0) {
		eas_heap_free(heap, ptr);
		return NULL;
	}

	/* Grow in place when possible (never moves, alignment kept).
	 * The engine's realloc would also work, but its move path
	 * allocates through plain tlsf_malloc -- a 4-byte-aligned
	 * pointer on 32-bit -- so the adapter handles the move
	 * itself with the aligned allocation above. */
	size_t old_payload = tlsf_block_size(ptr);

	if (tlsf_resize_inplace(heap->impl->tlsf, ptr, bytes) == 0) {
		size_t new_payload = tlsf_block_size(ptr);
		long delta = (long)new_payload - (long)old_payload;

#if CONFIG_HEAP_STATS
		heap->impl->used = (size_t)((long)heap->impl->used + delta);
		if (heap->impl->used > heap->impl->max_used)
			heap->impl->max_used = heap->impl->used;
#endif
		return ptr;
	}

	void *p = eas_heap_malloc(heap, bytes);

	if (p == NULL)
		return NULL;
	memcpy(p, ptr, old_payload < bytes ? old_payload : bytes);
	eas_heap_free(heap, ptr);
	return p;
}

bool eas_heap_resize_inplace(struct eas_heap *heap, void *ptr, size_t bytes)
{
	if (heap == NULL || heap->impl == NULL || ptr == NULL || bytes == 0)
		return false;

	struct eas_heap_impl *impl = impl_of(heap);
	size_t old_payload = tlsf_block_size(ptr);

	if (tlsf_resize_inplace(impl->tlsf, ptr, bytes) != 0)
		return false;

	size_t new_payload = tlsf_block_size(ptr);
	long delta = (long)new_payload - (long)old_payload;

#if CONFIG_HEAP_STATS
	impl->used = (size_t)((long)impl->used + delta);
	if (impl->used > impl->max_used)
		impl->max_used = impl->used;
#endif
	return true;
}

size_t eas_heap_usable_size(struct eas_heap *heap, void *ptr)
{
	if (heap == NULL || heap->impl == NULL || ptr == NULL)
		return 0;
	return tlsf_block_size(ptr);
}

/* ---------------- diagnostics ---------------------------------------- */

struct count_ctx {
	size_t nfree;
};

static void count_free(void *ptr, size_t size, int used, void *user)
{
	(void)ptr;
	(void)size;
	if (used == 0)
		((struct count_ctx *)user)->nfree++;
}

int eas_heap_info_get(struct eas_heap *heap, struct eas_heap_info *info)
{
	if (heap == NULL || heap->impl == NULL || info == NULL)
		return -EINVAL;

	struct eas_heap_impl *impl = impl_of(heap);

#if CONFIG_HEAP_STATS
	info->total = impl->total;
	info->used = impl->used;
	info->max_used = impl->max_used;
	info->nalloc = impl->nalloc;
	info->free = (impl->total > impl->used) ? impl->total - impl->used : 0;

	struct count_ctx ctx = {0};

	for (unsigned int i = 0; i < impl->nregions; i++)
		tlsf_walk_pool(impl->regions[i].pool, count_free, &ctx);
	info->nfree = ctx.nfree;
#else
	info->total = 0;
	info->used = 0;
	info->max_used = 0;
	info->free = 0;
	info->nalloc = 0;
	info->nfree = 0;
#endif
	return 0;
}

bool eas_heap_validate(struct eas_heap *heap)
{
	if (heap == NULL || heap->impl == NULL)
		return false;

#if !CONFIG_HEAP_VALIDATE
	return true;
#else
	return tlsf_check(impl_of(heap)->tlsf) == 0;
#endif
}
