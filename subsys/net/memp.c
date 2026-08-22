/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief memory pool implementation
 *
 */

#include "memp.h"

void memp_init(const struct memp_des *memp)
{
    struct memp_block **free = memp->free;
    for (int i = 0; i < memp->size; i++) {
        struct memp_block *b = (struct memp_block *)(memp->mem + memp->size * i);
        b->next = *free;
        *free = b;
    }
}

void *memp_alloc(const struct memp_des *memp)
{
    struct memp_block **free = memp->free;
    if (*free != NULL) {
        *free = (*free)->next;
    }
    return *free;
}

void memp_free(const struct memp_des *memp, void *mem)
{
    struct memp_block **free = memp->free;
    struct memp_block *b = (struct memp_block *)mem;
    b->next = *free;
    *free = b;
}
