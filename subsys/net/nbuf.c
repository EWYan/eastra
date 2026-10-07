/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network buffer (nbuf) implementation
 *
 * Flat contiguous buffer with headroom, reference counting, and
 * push/pull/append operations.  Each nbuf is a single allocation:
 *
 *   [struct nbuf] [headroom] [payload ...]
 *
 * The struct is placed at the start of the allocation so a single
 * eas_malloc / eas_free pair manages the entire object.
 *
 * Allocations prefer the devicetree-described static pool set
 * (eas,nbuf-pools: blocks, no heap lock from the RX interrupt) --
 * first fit over the capacity-ascending table, a full pool falling
 * through to the next class -- and fall back to the heap.
 */

#include <stddef.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/compiler.h>
#include <eas/mm.h>

#include <eas/net/nbuf.h>

#include <generated/dt_devices.h>

#include "memp.h"
#include "nbuf.h"

/* The eas,nbuf-pools instance (extern in dt_devices.h) exists only
 * when board.dts describes one; boards without it run every nbuf on
 * the heap.  Referenced by its template-guaranteed symbol, not the
 * DT_<label> macro, so an unlabeled node still works. */

void nbuf_init(void)
{
#ifdef DT_HAS_NBUF
	for (unsigned int i = 0; i < dt_nbuf_0.count; i++)
		memp_init(dt_nbuf_0.pools[i]);
#endif
}

/* Serve one pool block, or NULL.  Pool state is shared with the RX
 * interrupt, so the alloc/free critical sections must lock
 * interrupts, not the net mutex.  The helpers (and the whole static
 * pool set) exist only when the devicetree describes one -- boards
 * without the eas,nbuf-pools node run every nbuf on the heap. */
#ifdef DT_HAS_NBUF
static struct nbuf *pool_alloc(const struct memp_des *pool)
{
	unsigned int flag = arch_irq_lock();
	struct nbuf *nb = memp_alloc(pool);

	arch_irq_restore(flag);
	return nb;
}

static void pool_free(const struct memp_des *pool, struct nbuf *nb)
{
	unsigned int flag = arch_irq_lock();

	memp_free(pool, nb);
	arch_irq_restore(flag);
}
#endif /* DT_HAS_NBUF */

static inline void nbuf_fill(struct nbuf *nb, uint16_t headroom, uint16_t size)
{
	nb->head = (uint8_t *)eas_align_up_ptr(nb + 1, NBUF_ALIGN);
	nb->payload = nb->head + headroom;
	nb->size = headroom + size;
	nb->len = 0;
	nb->ref = 1;
	nb->flags = 0;
}

struct nbuf *nbuf_alloc(uint16_t headroom, uint16_t size)
{
#ifdef DT_HAS_NBUF
	uint32_t need = (uint32_t)headroom + size;

	/* First fit over the capacity-ascending table: the smallest class
	 * that fits serves the request, a full class falls through to the
	 * next larger one, and the heap is the last resort.  Capacity is
	 * the block size minus the nbuf header overhead. */
	for (unsigned int i = 0; i < dt_nbuf_0.count; i++) {
		const struct memp_des *des = dt_nbuf_0.pools[i];
		uint32_t capacity = (uint32_t)des->size - NBUF_POOL_OVERHEAD;

		if (need > capacity)
			continue;
		struct nbuf *nb = pool_alloc(des);

		if (nb != NULL) {
			nbuf_fill(nb, headroom, size);
			return nb;
		}
	}
#endif
	{
		size_t total = NBUF_POOL_OVERHEAD + headroom + size;
		struct nbuf *nb = eas_malloc(total);

		if (nb == NULL)
			return NULL;
		nbuf_fill(nb, headroom, size);
		return nb;
	}
}

void nbuf_free(struct nbuf *nb)
{
	if (nb == NULL)
		return;
	nb->ref--;
	if (nb->ref == 0) {
#ifdef DT_HAS_NBUF
		uint8_t *block = (uint8_t *)nb;

		for (unsigned int i = 0; i < dt_nbuf_0.count; i++) {
			const struct memp_des *des = dt_nbuf_0.pools[i];
			uint8_t *end = des->mem + (uint32_t)des->num * des->size;

			if (block >= des->mem && block < end) {
				pool_free(des, nb);
				return;
			}
		}
#endif
		eas_free(nb);
	}
}

void *nbuf_push(struct nbuf *nb, uint16_t size)
{
	if (nb == NULL)
		return NULL;
	if (nbuf_headroom(nb) < size)
		return NULL;
	nb->payload -= size;
	nb->len += size;
	return nb->payload;
}

void *nbuf_pull(struct nbuf *nb, uint16_t size)
{
	if (nb == NULL || size > nb->len)
		return NULL;
	void *old = nb->payload;
	nb->payload += size;
	nb->len -= size;
	return old;
}

void *nbuf_data(const struct nbuf *nb, uint16_t offset)
{
	if (nb == NULL || offset > nb->len)
		return NULL;
	return nb->payload + offset;
}

void *nbuf_put(struct nbuf *nb, uint16_t size)
{
	if (nb == NULL)
		return NULL;
	if ((uint32_t)nb->len + size > nb->size)
		return NULL;
	void *old = nb->payload + nb->len;
	nb->len += size;
	return old;
}
