/*
 * Copyright (c) 2026 eastra contributors
 *
 * Host-side test for include/eas/dlist.h.
 */

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <eas/dlist.h>

struct item {
    int v;
    struct eas_dlist_node node;
};

static void test_init_empty(void)
{
    struct eas_dlist list;
    eas_dlist_init(&list);

    assert(eas_dlist_is_empty(&list));
    assert(eas_dlist_length(&list) == 0);
    assert(eas_dlist_peek_head(&list) == NULL);
    assert(eas_dlist_peek_tail(&list) == NULL);

    EAS_DLIST_DECLARE(l2);
    assert(eas_dlist_is_empty(&l2));

    printf("  init/empty OK\n");
}

static void test_append_prepend(void)
{
    struct eas_dlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_dlist_init(&list);
    eas_dlist_append(&list, &a.node);
    eas_dlist_append(&list, &b.node);
    eas_dlist_prepend(&list, &c.node);

    /* Order should now be: c, a, b */
    assert(eas_dlist_length(&list) == 3);

    struct eas_dlist_node *n = eas_dlist_peek_head(&list);
    assert(eas_dlist_entry(n, struct item, node)->v == 3);
    n = n->next;
    assert(eas_dlist_entry(n, struct item, node)->v == 1);
    n = n->next;
    assert(eas_dlist_entry(n, struct item, node)->v == 2);

    assert(eas_dlist_entry(eas_dlist_peek_tail(&list),
                          struct item, node)->v == 2);

    printf("  append/prepend OK\n");
}

static void test_insert(void)
{
    struct eas_dlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_dlist_init(&list);
    eas_dlist_append(&list, &a.node);
    eas_dlist_append(&list, &c.node);

    /* Insert b between a and c */
    eas_dlist_insert_after(&a.node, &b.node);
    assert(eas_dlist_length(&list) == 3);

    struct eas_dlist_node *n = eas_dlist_peek_head(&list);
    assert(eas_dlist_entry(n, struct item, node)->v == 1);
    assert(eas_dlist_entry(n->next, struct item, node)->v == 2);
    assert(eas_dlist_entry(n->next->next, struct item, node)->v == 3);

    struct item x = {99, {0}};
    eas_dlist_insert_before(&b.node, &x.node);
    /* Order: a, x, b, c */
    n = eas_dlist_peek_head(&list);
    assert(eas_dlist_entry(n, struct item, node)->v == 1);
    assert(eas_dlist_entry(n->next, struct item, node)->v == 99);
    assert(eas_dlist_entry(n->next->next, struct item, node)->v == 2);
    assert(eas_dlist_entry(n->next->next->next, struct item, node)->v == 3);

    printf("  insert OK\n");
}

static void test_remove(void)
{
    struct eas_dlist list;
    struct item a = {1, {0}}, b = {2, {0}}, c = {3, {0}};

    eas_dlist_init(&list);
    eas_dlist_append(&list, &a.node);
    eas_dlist_append(&list, &b.node);
    eas_dlist_append(&list, &c.node);

    eas_dlist_remove(&b.node);
    assert(eas_dlist_length(&list) == 2);
    assert(!eas_dlist_node_in_list(&b.node));
    assert(eas_dlist_node_in_list(&a.node));

    assert(eas_dlist_remove_head(&list) == &a.node);
    assert(eas_dlist_remove_tail(&list) == &c.node);
    assert(eas_dlist_is_empty(&list));
    assert(eas_dlist_remove_head(&list) == NULL);
    assert(eas_dlist_remove_tail(&list) == NULL);

    printf("  remove OK\n");
}

static void test_iterate(void)
{
    struct eas_dlist list;
    struct item items[5];

    eas_dlist_init(&list);
    for (int i = 0; i < 5; i++) {
        items[i].v = i;
        eas_dlist_append(&list, &items[i].node);
    }

    /* for_each */
    int expected = 0;
    struct eas_dlist_node *n;
    eas_dlist_for_each(&list, n) {
        assert(eas_dlist_entry(n, struct item, node)->v == expected++);
    }
    assert(expected == 5);

    /* for_each_entry */
    expected = 0;
    struct item *it;
    eas_dlist_for_each_entry(&list, it, struct item, node) {
        assert(it->v == expected++);
    }
    assert(expected == 5);

    /* for_each_safe */
    struct eas_dlist_node *tmp;
    eas_dlist_for_each_safe(&list, n, tmp) {
        eas_dlist_remove(n);
    }
    assert(eas_dlist_is_empty(&list));

    printf("  iterate OK\n");
}

int main(void)
{
    test_init_empty();
    test_append_prepend();
    test_insert();
    test_remove();
    test_iterate();

    printf("\nAll dlist tests passed.\n");
    return 0;
}
