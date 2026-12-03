/*
 * Host-side tests for the kernel heap (kernel/mm/heap.c), built with AddressSanitizer and
 * UBSan. Panics are caught with longjmp so the corruption detectors can be tested.
 */
#include <arc/heap.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static jmp_buf g_jmp;
static int g_expect_panic;
static char g_panic_msg[160];
static int g_failures;
void arc_panic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_panic_msg, sizeof(g_panic_msg), fmt, ap);
    va_end(ap);
    if (!g_expect_panic) {
        fprintf(stderr, "UNEXPECTED PANIC: %s\n", g_panic_msg);
        abort();
    }
    longjmp(g_jmp, 1);
}
#define CHECK(cond, msg) do { if (!(cond)) { printf("FAIL %s (line %d)\n", msg, __LINE__); g_failures++; } } while (0)
static unsigned g_seed = 12345u;
static unsigned rnd(void)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return g_seed >> 8;
}
typedef struct {
    unsigned char *p;
    size_t n;
    unsigned char tag;
} slot_t;
static void fill(slot_t *s) { memset(s->p, s->tag, s->n); }
static int verify(const slot_t *s)
{
    for (size_t i = 0; i < s->n; i++) {
        if (s->p[i] != s->tag) {
            return 0;
        }
    }
    return 1;
}
static void test_random_stress(void)
{
    enum { ARENA = 256 * 1024, SLOTS = 600, OPS = 200000 };
    void *arena = aligned_alloc(64, ARENA);
    static slot_t slots[SLOTS];
    memset(slots, 0, sizeof(slots));
    CHECK(arc_heap_init(arena, ARENA) == 0, "init");
    for (int i = 0; i < OPS; i++) {
        slot_t *s = &slots[rnd() % SLOTS];
        if (s->p != NULL) {
            CHECK(verify(s), "payload intact before free");
            arc_free(s->p);
            s->p = NULL;
        } else {
            unsigned r = rnd() % 100u;
            size_t n = (r < 70u) ? 1u + rnd() % 200u : (r < 95u) ? 200u + rnd() % 2000u : 2000u + rnd() % 12000u;
            s->p = arc_malloc(n);
            if (s->p != NULL) {
                CHECK(((size_t)s->p & (sizeof(void *) * 2u - 1u)) == 0u, "alignment");
                s->n = n;
                s->tag = (unsigned char)(rnd() | 1u);
                fill(s);
            }
        }
        if (i % 5000 == 0) {
            CHECK(arc_heap_check() == 0, "heap check during stress");
        }
    }
    CHECK(arc_heap_check() == 0, "heap check after stress");
    for (int i = 0; i < SLOTS; i++) {
        if (slots[i].p != NULL) {
            CHECK(verify(&slots[i]), "payload intact at drain");
            arc_free(slots[i].p);
        }
    }
    arc_heap_stats_t st;
    arc_heap_get_stats(&st);
    CHECK(st.used_bytes == 0 && st.live_allocs == 0, "everything freed");
    CHECK(st.largest_free == st.arena_bytes, "heap fully coalesced back to one block");
    CHECK(arc_heap_check() == 0, "heap check at end");
    printf("stress: %u allocs, peak %zu of %zu bytes, %u failures handled\n", st.total_allocs,
           st.peak_used_bytes, st.arena_bytes, st.failed_allocs);
    free(arena);
}
static void test_exhaustion_and_recovery(void)
{
    enum { ARENA = 64 * 1024 };
    void *arena = aligned_alloc(64, ARENA);
    void *ptrs[2000];
    int n = 0;
    CHECK(arc_heap_init(arena, ARENA) == 0, "init small");
    while (n < 2000 && (ptrs[n] = arc_malloc(100)) != NULL) {
        n++;
    }
    CHECK(n > 100 && n < 2000, "heap eventually reports exhaustion");
    CHECK(arc_malloc(100) == NULL, "malloc fails cleanly when full");
    for (int i = 0; i < n; i += 2) {
        arc_free(ptrs[i]);
    }
    CHECK(arc_heap_check() == 0, "check with fragmented heap");
    for (int i = 1; i < n; i += 2) {
        arc_free(ptrs[i]);
    }
    arc_heap_stats_t st;
    arc_heap_get_stats(&st);
    CHECK(st.largest_free == st.arena_bytes, "fragmentation fully recovered");
    CHECK(arc_malloc(ARENA) == NULL, "oversized request refused");
    CHECK(arc_calloc(1u << 31, 1u << 31) == NULL, "calloc overflow refused");
    free(arena);
}
static void test_calloc_and_edges(void)
{
    void *arena = aligned_alloc(64, 32 * 1024);
    CHECK(arc_heap_init(arena, 32 * 1024) == 0, "init");
    CHECK(arc_malloc(0) == NULL, "malloc(0) is NULL");
    arc_free(NULL);
    unsigned char *z = arc_calloc(37, 3);
    int zero = z != NULL;
    for (int i = 0; z != NULL && i < 111; i++) {
        zero &= (z[i] == 0);
    }
    CHECK(zero, "calloc zeroes memory");
    arc_free(z);
    CHECK(arc_heap_init(NULL, 100) != 0, "init rejects NULL");
    CHECK(arc_heap_init(arena, 16) != 0, "init rejects tiny arena");
    free(arena);
}
static void test_corruption_detection(void)
{
    void *arena = aligned_alloc(64, 32 * 1024);
    CHECK(arc_heap_init(arena, 32 * 1024) == 0, "init");
    g_expect_panic = 1;
    unsigned char *p = arc_malloc(40);
    arc_free(p);
    if (setjmp(g_jmp) == 0) {
        arc_free(p);
        CHECK(0, "double free must panic");
    } else {
        CHECK(strstr(g_panic_msg, "double free") != NULL, "double free message");
    }
    unsigned char *q = arc_malloc(40);
    size_t usable = 64;                     /* 40 + guard rounds up to 48 bytes of payload */
    memset(q, 0xEE, usable);                /* run past the end of the allocation */
    if (setjmp(g_jmp) == 0) {
        arc_free(q);
        CHECK(0, "overflow must panic");
    } else {
        CHECK(strstr(g_panic_msg, "overflow") != NULL, "overflow message");
    }
    int local = 0;
    if (setjmp(g_jmp) == 0) {
        arc_free(&local);
        CHECK(0, "foreign pointer must panic");
    } else {
        CHECK(strstr(g_panic_msg, "foreign") != NULL, "foreign pointer message");
    }
    g_expect_panic = 0;
    free(arena);
}
int main(void)
{
    test_random_stress();
    test_exhaustion_and_recovery();
    test_calloc_and_edges();
    test_corruption_detection();
    if (g_failures == 0) {
        printf("heap host tests: ALL PASS\n");
        return 0;
    }
    printf("heap host tests: %d FAILURE(S)\n", g_failures);
    return 1;
}
