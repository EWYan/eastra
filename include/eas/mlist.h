/*
 * Copyright (c) 2026 Chengdong Wang <wangcd91@gmail.com>
 */

/**
 * @file
 * @brief Doubly-linked list implementation
 *
 * Sentinel-based circular doubly-linked list with O(1) append/prepend/
 * insert/remove and O(1) length query. The sentinel node reuses its third
 * union slot for the node counter, avoiding any wasted space.
 */

#ifndef EAS_MLIST_H
#define EAS_MLIST_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

struct eas_mlist;

struct eas_mlist_node {
    struct eas_mlist_node *next;
    struct eas_mlist_node *prev;
    union {
        struct eas_mlist *list;  /* 节点：所属链表 */
        volatile uint32_t count; /* 哨兵：节点计数 */
    };
};

struct eas_mlist {
    struct eas_mlist_node head; /* 哨兵节点 */
};

#define eas_mlist_entry(ptr, type, member) ((type *)((uintptr_t)(ptr) - offsetof(type, member)))

#define EAS_MLIST_INIT(name)            \
    {                                   \
        {                               \
            &(name).head, &(name).head, \
            {                           \
                .count = 0              \
            }                           \
        }                               \
    }

#define EAS_MLIST_DECLARE(name) struct eas_mlist name = EAS_MLIST_INIT(name)

#define EAS_MLIST_NODE_INIT(name) \
    {                             \
        NULL, NULL,               \
        {                         \
            .list = NULL          \
        }                         \
    }

static inline void eas_mlist_init(struct eas_mlist *list)
{
    list->head.next  = &list->head;
    list->head.prev  = &list->head;
    list->head.count = 0;
}

static inline void eas_mlist_node_init(struct eas_mlist_node *node)
{
    node->prev = NULL;
    node->next = NULL;
    node->list = NULL;
}

static inline bool eas_mlist_is_empty(const struct eas_mlist *list)
{
    return list->head.count == 0;
}

static inline bool eas_mlist_node_in_list(const struct eas_mlist_node *node)
{
    return node->list != NULL;
}

static inline bool eas_mlist_node_in(const struct eas_mlist_node *node,
                                     const struct eas_mlist *list)
{
    return node->list == list;
}

static inline struct eas_mlist_node *eas_mlist_peek_head(struct eas_mlist *list)
{
    struct eas_mlist_node *first = list->head.next;
    return (first == &list->head) ? NULL : first;
}

static inline struct eas_mlist_node *eas_mlist_peek_tail(struct eas_mlist *list)
{
    struct eas_mlist_node *last = list->head.prev;
    return (last == &list->head) ? NULL : last;
}

static inline void eas_mlist_add(struct eas_mlist *list, struct eas_mlist_node *node,
                                 struct eas_mlist_node *prev, struct eas_mlist_node *next)
{
    node->prev = prev;
    node->next = next;
    node->list = list;
    prev->next = node;
    next->prev = node;
    list->head.count++;
}

static inline void eas_mlist_append(struct eas_mlist *list, struct eas_mlist_node *node)
{
    eas_mlist_add(list, node, list->head.prev, &list->head);
}

static inline void eas_mlist_prepend(struct eas_mlist *list, struct eas_mlist_node *node)
{
    eas_mlist_add(list, node, &list->head, list->head.next);
}

static inline void eas_mlist_insert_after(struct eas_mlist *list, struct eas_mlist_node *after,
                                          struct eas_mlist_node *node)
{
    eas_mlist_add(list, node, after, after->next);
}

static inline void eas_mlist_insert_before(struct eas_mlist *list, struct eas_mlist_node *before,
                                           struct eas_mlist_node *node)
{
    eas_mlist_add(list, node, before->prev, before);
}

static inline void eas_mlist_remove(struct eas_mlist_node *node)
{
    struct eas_mlist *list = node->list;
    node->prev->next       = node->next;
    node->next->prev       = node->prev;
    node->prev             = NULL;
    node->next             = NULL;
    node->list             = NULL;
    list->head.count--;
}

static inline struct eas_mlist_node *eas_mlist_remove_head(struct eas_mlist *list)
{
    struct eas_mlist_node *node = eas_mlist_peek_head(list);
    if (node != NULL)
        eas_mlist_remove(node);
    return node;
}

static inline struct eas_mlist_node *eas_mlist_remove_tail(struct eas_mlist *list)
{
    struct eas_mlist_node *node = eas_mlist_peek_tail(list);
    if (node != NULL)
        eas_mlist_remove(node);
    return node;
}

static inline unsigned int eas_mlist_length(const struct eas_mlist *list)
{
    return list->head.count;
}

#define eas_mlist_for_each(list, node) \
    for ((node) = (list)->head.next; (node) != &(list)->head; (node) = (node)->next)

#define eas_mlist_for_each_safe(list, node, tmp)                                    \
    for ((node) = (list)->head.next, (tmp) = (node)->next; (node) != &(list)->head; \
         (node) = (tmp), (tmp) = (node)->next)

#define eas_mlist_for_each_entry(list, entry, type, member)          \
    for ((entry) = eas_mlist_entry((list)->head.next, type, member); \
         &(entry)->member != &(list)->head;                          \
         (entry) = eas_mlist_entry((entry)->member.next, type, member))

#define eas_mlist_for_each_entry_safe(list, entry, tmp, type, member)   \
    for ((entry) = eas_mlist_entry((list)->head.next, type, member),    \
        (tmp)    = eas_mlist_entry((entry)->member.next, type, member); \
         &(entry)->member != &(list)->head;                             \
         (entry) = (tmp), (tmp) = eas_mlist_entry((entry)->member.next, type, member))

#endif /* EAS_MLIST_H */
