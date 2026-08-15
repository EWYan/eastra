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

#include <stddef.h>
#include <stdint.h>

#include <eas/compiler.h>
#include <eas/mm.h>

#include <eas/net/nbuf.h>

#if CONFIG_NET_NBUF_ALIGN
#define NBUF_ALIGN CONFIG_NET_NBUF_ALIGN
#else
#define NBUF_ALIGN (2U * sizeof(void *))
#endif

struct nbuf *nbuf_alloc(uint16_t headroom, uint16_t size)
{
    size_t total    = sizeof(struct nbuf) + eas_align_mask(NBUF_ALIGN) + headroom + size;
    struct nbuf *nb = eas_malloc(total);
    if (nb == NULL)
        return NULL;

    nb->head    = (uint8_t *)eas_align_up_ptr(nb + 1, NBUF_ALIGN);
    nb->payload = nb->head + headroom;
    nb->size    = headroom + size;
    nb->len     = 0;
    nb->ref     = 1;
    nb->flags   = 0;
    slist_node_init(&nb->node);
    return nb;
}

void nbuf_free(struct nbuf *nb)
{
    if (nb == NULL)
        return;
    nb->ref--;
    if (nb->ref <= 0)
        eas_free(nb);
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
