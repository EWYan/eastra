/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Network buffer (nbuf) implementation
 *
 * Flat contiguous buffer with headroom, reference counting, and
 * push/pull/append operations.  Each nbuf is a single heap allocation:
 *
 *   [struct nbuf] [headroom] [payload ...]
 *
 * The struct is placed at the start of the allocation so a single
 * eas_malloc / eas_free pair manages the entire object.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <eas/arch.h>
#include <eas/compiler.h>
#include <eas/mm.h>

#include <eas/net/nbuf.h>

#include "memp.h"

#if CONFIG_NET_NBUF_ALIGN
#define NBUF_ALIGN CONFIG_NET_NBUF_ALIGN
#else
#define NBUF_ALIGN (2U * sizeof(void *))
#endif

/* Standard-size packets (frame-sized RX copies, MSS-sized TCP and UDP
 * sends) come from a static pool instead of the heap: no per-packet
 * malloc/free, no fragmentation, and none of the jitter of taking the
 * heap lock from the RX interrupt.  Larger or odd-sized requests fall
 * back to the heap, so the pool is a pure fast path. */
#if CONFIG_NET_NBUF_POOL_SIZE > 0
#define NBUF_POOL MEMPOOL_DESC(net_nbuf_pool)
MEMPOOL_DECLARE(net_nbuf_pool, CONFIG_NET_NBUF_POOL_SIZE,
		sizeof(struct nbuf) + eas_align_mask(NBUF_ALIGN) + NET_NBUF_HEADROOM +
			NET_NBUF_PAYLOAD_SIZE);
#endif

void nbuf_init(void)
{
#if CONFIG_NET_NBUF_POOL_SIZE > 0
	memp_init(NBUF_POOL);
#endif
}

struct nbuf *nbuf_alloc(uint16_t headroom, uint16_t size)
{
	struct nbuf *nb = NULL;
	bool pooled = false;

	/* The pool blocks fit headroom + payload up to the standard
	 * frame budget; anything else goes to the heap.  Pool state is
	 * shared with the RX interrupt, so the alloc/free critical
	 * sections must lock interrupts, not the net mutex. */
#if CONFIG_NET_NBUF_POOL_SIZE > 0
	if (headroom <= NET_NBUF_HEADROOM && size <= NET_NBUF_PAYLOAD_SIZE) {
		unsigned int flag = arch_irq_lock();

		nb = memp_alloc(NBUF_POOL);
		arch_irq_restore(flag);
		pooled = (nb != NULL);
	}
#endif
	if (!pooled) {
		size_t total = sizeof(struct nbuf) + eas_align_mask(NBUF_ALIGN) + headroom + size;

		nb = eas_malloc(total);
		if (nb == NULL)
			return NULL;
	}

	nb->head = (uint8_t *)eas_align_up_ptr(nb + 1, NBUF_ALIGN);
	nb->payload = nb->head + headroom;
	nb->size = headroom + size;
	nb->len = 0;
	nb->ref = 1;
	nb->flags = pooled ? NBUF_FLAG_POOLED : 0;
	return nb;
}

void nbuf_free(struct nbuf *nb)
{
	if (nb == NULL)
		return;
	nb->ref--;
	if (nb->ref <= 0) {
#if CONFIG_NET_NBUF_POOL_SIZE > 0
		if (nb->flags & NBUF_FLAG_POOLED) {
			unsigned int flag = arch_irq_lock();

			memp_free(NBUF_POOL, nb);
			arch_irq_restore(flag);
			return;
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
