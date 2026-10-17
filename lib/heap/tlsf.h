/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 * SPDX-License-Identifier: MIT
 *
 * TLSF engine interface -- see tlsf.c for provenance.  The control
 * block lives inside the first pool added to a heap instance; every
 * pool added later shares it.  Callers serialize access.
 */

#ifndef EAS_LIB_HEAP_TLSF_H
#define EAS_LIB_HEAP_TLSF_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque engine state (the control block). */
typedef struct control_s *tlsf_t;

/* Opaque pool handle (one per added region). */
typedef struct pool_s *pool_t;

typedef void (*tlsf_walker)(void *ptr, size_t size, int used, void *user);

/** Create the engine and its first pool in mem[0, bytes). */
tlsf_t tlsf_create_with_pool(void *mem, size_t bytes);

/** Add another pool to an existing engine instance. */
pool_t tlsf_add_pool(tlsf_t tlsf, void *mem, size_t bytes);

/** Remove a pool added with tlsf_add_pool (must be empty). */
void tlsf_remove_pool(tlsf_t tlsf, pool_t pool);

void tlsf_destroy(tlsf_t tlsf);

pool_t tlsf_get_pool(tlsf_t tlsf);

void *tlsf_malloc(tlsf_t tlsf, size_t size);

/** Allocate with a stricter power-of-two alignment. */
void *tlsf_memalign(tlsf_t tlsf, size_t align, size_t size);

/** Free; returns the payload size that was freed (0 on failure). */
size_t tlsf_free(tlsf_t tlsf, const void *ptr);

void *tlsf_realloc(tlsf_t tlsf, void *ptr, size_t size);

/** Resize in place when possible: 0 on success, -1 when the block
 *  would have to move (or the arguments are invalid). */
int tlsf_resize_inplace(tlsf_t tlsf, void *ptr, size_t size);

/** Usable payload size of an allocated block. */
size_t tlsf_block_size(void *ptr);

size_t tlsf_size(void);
size_t tlsf_align_size(void);
size_t tlsf_block_size_min(void);
size_t tlsf_block_size_max(void);
size_t tlsf_pool_overhead(void);
size_t tlsf_alloc_overhead(void);

/** Walk every block of one pool (used/free, payload size). */
void tlsf_walk_pool(pool_t pool, tlsf_walker walker, void *user);

/** Full integrity check: 0 = consistent, -1 = corrupt. */
int tlsf_check(tlsf_t tlsf);
int tlsf_check_pool(pool_t pool);

#ifdef __cplusplus
}
#endif

#endif /* EAS_LIB_HEAP_TLSF_H */
