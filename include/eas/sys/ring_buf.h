/*
 * Copyright (c) 2026 eastra contributors
 */

#ifndef EAS_SYS_RING_BUF_H
#define EAS_SYS_RING_BUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ring_buf {
    size_t head;
    size_t tail;
    size_t size;
    uint8_t *buffer;
} ring_buf_t;

bool ring_buf_init(ring_buf_t *ring_buf, void *buffer, size_t size);

size_t ring_buf_get_size(const ring_buf_t *ring_buf);

size_t ring_buf_get_space(const ring_buf_t *ring_buf);

bool ring_buf_is_full(const ring_buf_t *ring_buf);

bool ring_buf_is_empty(const ring_buf_t *ring_buf);

void ring_buf_move_tail(ring_buf_t *ring_buf, size_t size);

void ring_buf_move_head(ring_buf_t *ring_buf, size_t size);

bool ring_buf_is_less_or_equal(const ring_buf_t *ring_buf,
                                 size_t left, size_t right);

size_t ring_buf_add_data(ring_buf_t *ring_buf, size_t offset,
                           const void *data, size_t size);

size_t ring_buf_get_data(ring_buf_t *ring_buf, size_t offset,
                           void *data, size_t size, bool peek);

size_t ring_buf_trim(ring_buf_t *ring_buf, size_t size);

#ifdef __cplusplus
}
#endif

#endif /* EAS_SYS_RING_BUF_H */
