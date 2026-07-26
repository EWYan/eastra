/*
 * Copyright (c) 2026 eastra contributors
 */

/**
 * @file
 * @brief Target-side default-heap tests (shell command)
 *
 * Runs on the real qemu_riscv64 board.  Invoked from the shell as
 * "test_mm".  Exercises the @c eas_malloc family declared in
 * <eas/mm.h> against the default heap set up by the board init.
 *
 * Coverage:
 *   - eas_malloc / eas_free round-trip
 *   - eas_calloc returns zeroed memory
 *   - eas_realloc grow / shrink / NULL / 0
 *   - eas_aligned_alloc honours the requested alignment
 *   - eas_malloc_info reports sane statistics
 *   - repeated alloc/free loop does not leak (max_used stays bounded)
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <eas/mm.h>
#include <eas/shell.h>
#include <eas/sys/printk.h>

#include "../../lib/heap/heap_internal.h"   /* EAS_HEAP_ALIGN */

static int g_failures;

#define TEST_CHECK(cond, msg)                                  \
    do {                                                       \
        if (!(cond)) {                                         \
            printk("  FAIL: %s\n", msg);                       \
            g_failures++;                                      \
        }                                                      \
    } while (0)

/* ---- basic malloc / free ----------------------------------------------- */

static void test_malloc_free_basic(void)
{
    void *p = eas_malloc(64);
    TEST_CHECK(p != NULL, "malloc(64) returned NULL");

    memset(p, 0xAB, 64);
    TEST_CHECK(((unsigned char *)p)[0] == 0xAB, "write to malloc'd memory failed");
    TEST_CHECK(((unsigned char *)p)[63] == 0xAB, "write at end of block failed");

    eas_free(p);
    printk("  malloc/free basic OK\n");
}

static void test_malloc_zero_returns_null(void)
{
    void *p = eas_malloc(0);
    TEST_CHECK(p == NULL, "malloc(0) did not return NULL");
    eas_free(NULL);  /* must be a no-op */
    printk("  malloc(0) / free(NULL) OK\n");
}

/* ---- calloc ------------------------------------------------------------ */

static void test_calloc_zeroes(void)
{
    unsigned char *p = eas_calloc(8, 16);
    TEST_CHECK(p != NULL, "calloc(8,16) returned NULL");

    bool all_zero = true;
    for (int i = 0; i < 128; i++) {
        if (p[i] != 0) { all_zero = false; break; }
    }
    TEST_CHECK(all_zero, "calloc memory not zeroed");

    eas_free(p);
    printk("  calloc zeroes OK\n");
}

static void test_calloc_overflow(void)
{
    /* n * size overflows SIZE_MAX -> must return NULL, not allocate. */
    void *p = eas_calloc((size_t)-1, 2);
    TEST_CHECK(p == NULL, "calloc overflow did not return NULL");
    printk("  calloc overflow OK\n");
}

/* ---- realloc ----------------------------------------------------------- */

static void test_realloc_null_acts_as_malloc(void)
{
    void *p = eas_realloc(NULL, 32);
    TEST_CHECK(p != NULL, "realloc(NULL,32) returned NULL");
    eas_free(p);
    printk("  realloc(NULL) acts as malloc OK\n");
}

static void test_realloc_grow_preserves_data(void)
{
    unsigned char *p = eas_malloc(16);
    TEST_CHECK(p != NULL, "malloc(16) returned NULL");
    for (int i = 0; i < 16; i++) p[i] = (unsigned char)i;

    unsigned char *q = eas_realloc(p, 128);
    TEST_CHECK(q != NULL, "realloc(16 -> 128) returned NULL");

    bool ok = true;
    for (int i = 0; i < 16; i++) {
        if (q[i] != (unsigned char)i) { ok = false; break; }
    }
    TEST_CHECK(ok, "realloc grow did not preserve first 16 bytes");

    eas_free(q);
    printk("  realloc grow preserves data OK\n");
}

static void test_realloc_shrink(void)
{
    unsigned char *p = eas_malloc(256);
    TEST_CHECK(p != NULL, "malloc(256) returned NULL");
    for (int i = 0; i < 256; i++) p[i] = (unsigned char)i;

    unsigned char *q = eas_realloc(p, 32);
    TEST_CHECK(q != NULL, "realloc(256 -> 32) returned NULL");

    bool ok = true;
    for (int i = 0; i < 32; i++) {
        if (q[i] != (unsigned char)i) { ok = false; break; }
    }
    TEST_CHECK(ok, "realloc shrink did not preserve first 32 bytes");

    eas_free(q);
    printk("  realloc shrink OK\n");
}

static void test_realloc_zero_frees(void)
{
    void *p = eas_malloc(64);
    TEST_CHECK(p != NULL, "malloc(64) returned NULL");

    void *q = eas_realloc(p, 0);
    TEST_CHECK(q == NULL, "realloc(p,0) did not return NULL");
    /* p is now freed; double-free would corrupt the heap -- not tested. */
    printk("  realloc(p,0) frees OK\n");
}

/* ---- aligned_alloc ----------------------------------------------------- */

static void test_aligned_alloc(void)
{
    /*
     * The default heap guarantees EAS_HEAP_ALIGN alignment for every
     * allocation.  Larger alignments take the over-allocate + re-carve
     * path in eas_heap_aligned_alloc: the aligned tail becomes the
     * allocated chunk and the leading slack is returned to the free
     * list, so the pointer stays free-able.
     */
    static const size_t aligns[] = {
        EAS_HEAP_ALIGN, 32, 64, 128, 256, 512, 1024, 2048, 4096
    };

    for (size_t i = 0; i < sizeof(aligns) / sizeof(aligns[0]); i++) {
        size_t a = aligns[i];
        void *p = eas_aligned_alloc(a, 100);
        TEST_CHECK(p != NULL, "aligned_alloc returned NULL");
        TEST_CHECK(((uintptr_t)p & (a - 1)) == 0,
                   "aligned_alloc returned misaligned pointer");
        /* Exercise the returned pointer so a stale-header bug in free
         * surfaces as a crash rather than silently passing. */
        memset(p, 0x5A, 100);
        eas_free(p);
    }

    /* align == 0 is documented as "natural alignment". */
    void *p = eas_aligned_alloc(0, 64);
    TEST_CHECK(p != NULL, "aligned_alloc(0,...) returned NULL");
    TEST_CHECK(((uintptr_t)p & (EAS_HEAP_ALIGN - 1)) == 0,
               "aligned_alloc(0,...) misaligned");
    eas_free(p);

    printk("  aligned_alloc OK\n");
}

/* ---- malloc_info ------------------------------------------------------- */

static void test_malloc_info_sane(void)
{
    struct eas_heap_info info;
    int ret = eas_malloc_info(&info);
    TEST_CHECK(ret == 0, "malloc_info returned error");
    TEST_CHECK(info.total > 0, "info.total is zero");
    TEST_CHECK(info.max_used >= info.used, "max_used < used");

    printk("  malloc_info: total=%d used=%d max_used=%d nalloc=%d\n",
           (int)info.total, (int)info.used,
           (int)info.max_used, (int)info.nalloc);
    printk("  malloc_info OK\n");
}

/* ---- leak check: repeated alloc/free ----------------------------------- */

static void test_repeated_alloc_free_no_leak(void)
{
    struct eas_heap_info before, after;
    eas_malloc_info(&before);

    for (int i = 0; i < 100; i++) {
        void *p = eas_malloc(64);
        if (p == NULL) { g_failures++; break; }
        eas_free(p);
    }

    eas_malloc_info(&after);
    /* used must return to the same value; max_used may have grown. */
    TEST_CHECK(after.used == before.used,
               "repeated alloc/free leaked (used changed)");

    printk("  repeated alloc/free no leak OK "
           "(used=%d before=%d max_used=%d)\n",
           (int)after.used, (int)before.used,
           (int)after.max_used);
}

/* ---- fragmentation stress ---------------------------------------------- */

static void test_mixed_sizes(void)
{
    enum { N = 16 };
    void *ptrs[N];
    size_t sizes[N] = { 24, 128, 7, 256, 64, 1024, 3, 512,
                        96, 32, 2048, 16, 8, 4096, 48, 200 };

    for (int i = 0; i < N; i++) {
        ptrs[i] = eas_malloc(sizes[i]);
        TEST_CHECK(ptrs[i] != NULL, "mixed: malloc returned NULL");
    }
    /* Free even-indexed, then realloc odd-indexed. */
    for (int i = 0; i < N; i += 2) {
        eas_free(ptrs[i]);
        ptrs[i] = NULL;
    }
    for (int i = 1; i < N; i += 2) {
        ptrs[i] = eas_realloc(ptrs[i], sizes[i] * 2);
        TEST_CHECK(ptrs[i] != NULL, "mixed: realloc returned NULL");
    }
    for (int i = 0; i < N; i++) {
        if (ptrs[i] != NULL) eas_free(ptrs[i]);
    }

    printk("  mixed sizes OK\n");
}

/* ---- shell entry ------------------------------------------------------- */

static void test_mm_cmd(struct eas_shell_cmd *self,
                        uint32_t argc, char *argv[])
{
    (void)self;
    (void)argc;
    (void)argv;

    g_failures = 0;
    printk("\n[test_mm] running...\n");

    test_malloc_free_basic();
    test_malloc_zero_returns_null();
    test_calloc_zeroes();
    test_calloc_overflow();
    test_realloc_null_acts_as_malloc();
    test_realloc_grow_preserves_data();
    test_realloc_shrink();
    test_realloc_zero_frees();
    test_aligned_alloc();
    test_malloc_info_sane();
    test_repeated_alloc_free_no_leak();
    test_mixed_sizes();

    if (g_failures == 0)
        printk("[test_mm] ALL PASSED\n");
    else
        printk("[test_mm] %d FAILURE(S)\n", g_failures);
}

EAS_SHELL_CMD_ADD(test_mm, test_mm_cmd,
                  "run default-heap (eas_malloc) tests on target");
