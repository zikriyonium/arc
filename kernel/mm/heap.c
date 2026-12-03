/*
 * TLSF heap. Block layout (header is 2 words, so payloads are 2*sizeof(void*) aligned):
 *
 *   +-----------+-----------+------------------------------+
 *   | prev_phys | size|flags | payload ...                  |
 *   +-----------+-----------+------------------------------+
 *
 * Free blocks keep their free-list links in the payload. An allocated block ends with a
 * 4-byte guard word. A zero-size "used" sentinel closes the arena.
 */
#include <arc/arch/cpu.h>
#include <arc/heap.h>
#include <arc/lib/string.h>
#include <arc/panic.h>
#include <stdbool.h>
#include <stdint.h>
#if __SIZEOF_POINTER__ == 8
#define ALIGN_LOG2 4u
#else
#define ALIGN_LOG2 3u
#endif
#define HEAP_ALIGN   (1u << ALIGN_LOG2)
#define SL_LOG2      5u
#define SL_COUNT     (1u << SL_LOG2)
#define FL_SHIFT     (SL_LOG2 + ALIGN_LOG2)
#define FL_MAX       28u                        /* largest block class: 2^28 bytes */
#define FL_COUNT     (FL_MAX - FL_SHIFT + 1u)
#define SMALL_SIZE   ((size_t)1 << FL_SHIFT)
#define BLK_FREE       ((size_t)1)
#define BLK_PREV_FREE  ((size_t)2)
#define BLK_FLAGS      ((size_t)3)
#define GUARD_WORD     0xA5C3E1F7u
#define POISON_BYTE    0xDD
typedef struct block {
    struct block *prev_phys;
    size_t size;                /* payload size | flags */
} block_t;
typedef struct {
    block_t *next;
    block_t *prev;
} links_t;
#define BLK_HDR   sizeof(block_t)
#define BLK_MIN   sizeof(links_t)
#define BLK_MAX   ((size_t)1 << FL_MAX)
ARC_STATIC_ASSERT(sizeof(block_t) == HEAP_ALIGN, "block header must equal the alignment");
typedef struct {
    uint32_t fl_bitmap;
    uint32_t sl_bitmap[FL_COUNT];
    block_t *bins[FL_COUNT][SL_COUNT];
    uintptr_t start;
    uintptr_t end;
    size_t arena_bytes;
    size_t used;
    size_t peak;
    uint32_t live;
    uint32_t total;
    uint32_t failed;
    bool ready;
} heap_t;
static heap_t g_heap;
/* ---- small helpers ---- */
static size_t blk_size(const block_t *b) { return b->size & ~BLK_FLAGS; }
static bool blk_is_free(const block_t *b) { return (b->size & BLK_FREE) != 0u;
}
static bool blk_prev_is_free(const block_t *b) { return (b->size & BLK_PREV_FREE) != 0u; }
static void *blk_payload(const block_t *b) { return (void *)((uintptr_t)b + BLK_HDR); }
static block_t *blk_from_payload(void *p) { return (block_t *)((uintptr_t)p - BLK_HDR); }
static block_t *blk_next(const block_t *b) { return (block_t *)((uintptr_t)b + BLK_HDR + blk_size(b)); }
static links_t *links(const block_t *b) { return (links_t *)blk_payload(b); }
static uint32_t *guard_of(const block_t *b)
{
    return (uint32_t *)((uintptr_t)blk_payload(b) + blk_size(b) - sizeof(uint32_t));
}
static size_t align_up(size_t v, size_t a) { return (v + a - 1u) & ~(a - 1u); }
static unsigned fls_sz(size_t x)
{
#if __SIZEOF_POINTER__ == 8
    return 63u - (unsigned)__builtin_clzll(x);
#else
    return 31u - (unsigned)__builtin_clz((unsigned)x);
#endif
}
/* Size class of a block of exactly `size` bytes. */
static void map_insert(size_t size, unsigned *fl, unsigned *sl)
{
    if (size < SMALL_SIZE) {
        *fl = 0u;
        *sl = (unsigned)(size / (SMALL_SIZE / SL_COUNT));
    } else {
        unsigned f = fls_sz(size);
        *sl = (unsigned)((size >> (f - SL_LOG2)) ^ ((size_t)1 << SL_LOG2));
        *fl = f - (FL_SHIFT - 1u);
    }
}
/* Smallest class guaranteed to hold `size` (rounds up so any block in it fits). */
static void map_search(size_t size, unsigned *fl, unsigned *sl)
{
    if (size >= SMALL_SIZE) {
        size += ((size_t)1 << (fls_sz(size) - SL_LOG2)) - 1u;
    }
    map_insert(size, fl, sl);
}
/* ---- free lists ---- */
static void insert_free(block_t *b)
{
    unsigned fl;
    unsigned sl;
    map_insert(blk_size(b), &fl, &sl);
    block_t *head = g_heap.bins[fl][sl];
    links(b)->next = head;
    links(b)->prev = NULL;
    if (head != NULL) {
        links(head)->prev = b;
    }
    g_heap.bins[fl][sl] = b;
    g_heap.fl_bitmap |= 1u << fl;
    g_heap.sl_bitmap[fl] |= 1u << sl;
}
static void remove_free(block_t *b)
{
    unsigned fl;
    unsigned sl;
    map_insert(blk_size(b), &fl, &sl);
    block_t *next = links(b)->next;
    block_t *prev = links(b)->prev;
    if (next != NULL) {
        links(next)->prev = prev;
    }
    if (prev != NULL) {
        links(prev)->next = next;
    } else {
        g_heap.bins[fl][sl] = next;
        if (next == NULL) {
            g_heap.sl_bitmap[fl] &= ~(1u << sl);
            if (g_heap.sl_bitmap[fl] == 0u) {
                g_heap.fl_bitmap &= ~(1u << fl);
            }
        }
    }
}
static block_t *find_suitable(unsigned *fl, unsigned *sl)
{
    uint32_t sl_map = g_heap.sl_bitmap[*fl] & (~0u << *sl);
    if (sl_map == 0u) {
        uint32_t fl_map = (*fl + 1u >= 32u) ? 0u : (g_heap.fl_bitmap & (~0u << (*fl + 1u)));
        if (fl_map == 0u) {
            return NULL;
        }
        *fl = (unsigned)__builtin_ctz(fl_map);
        sl_map = g_heap.sl_bitmap[*fl];
    }
    *sl = (unsigned)__builtin_ctz(sl_map);
    return g_heap.bins[*fl][*sl];
}
/* ---- block surgery ---- */
static void mark_used(block_t *b)
{
    b->size &= ~BLK_FREE;
    blk_next(b)->size &= ~BLK_PREV_FREE;
}
static void mark_free(block_t *b)
{
    b->size |= BLK_FREE;
    blk_next(b)->size |= BLK_PREV_FREE;
}
/* Cut the tail of free block b into its own free block (not yet listed). */
static block_t *split_block(block_t *b, size_t size)
{
    block_t *rest = (block_t *)((uintptr_t)blk_payload(b) + size);
    size_t rest_size = blk_size(b) - size - BLK_HDR;
    rest->size = rest_size | BLK_FREE;
    rest->prev_phys = b;
    blk_next(rest)->prev_phys = rest;
    b->size = size | (b->size & BLK_FLAGS);
    return rest;
}
static block_t *merge_prev(block_t *b)
{
    if (blk_prev_is_free(b)) {
        block_t *prev = b->prev_phys;
        remove_free(prev);
        prev->size = (blk_size(prev) + BLK_HDR + blk_size(b)) | (prev->size & BLK_FLAGS);
        blk_next(prev)->prev_phys = prev;
        return prev;
    }
    return b;
}
static block_t *merge_next(block_t *b)
{
    block_t *next = blk_next(b);
    if (blk_is_free(next)) {
        remove_free(next);
        b->size = (blk_size(b) + BLK_HDR + blk_size(next)) | (b->size & BLK_FLAGS);
        blk_next(b)->prev_phys = b;
    }
    return b;
}
/* ---- public API ---- */
arc_status_t arc_heap_init(void *mem, size_t bytes)
{
    uintptr_t start = align_up((uintptr_t)mem, HEAP_ALIGN);
    uintptr_t end = ((uintptr_t)mem + bytes) & ~((uintptr_t)HEAP_ALIGN - 1u);
    if (mem == NULL || end <= start || end - start < 4u * BLK_HDR + 2u * BLK_MIN) {
        return ARC_E_INVAL;
    }
    size_t payload = (end - start) - 2u * BLK_HDR;
    if (payload > BLK_MAX - 1u) {
        return ARC_E_INVAL;
    }
    memset(&g_heap, 0, sizeof(g_heap));
    g_heap.start = start;
    g_heap.end = end;
    g_heap.arena_bytes = payload;
    block_t *first = (block_t *)start;
    block_t *sentinel = (block_t *)(end - BLK_HDR);
    first->prev_phys = NULL;
    first->size = payload | BLK_FREE;
    sentinel->prev_phys = first;
    sentinel->size = BLK_PREV_FREE;         /* size 0, used, previous block is free */
    insert_free(first);
    g_heap.ready = true;
    return ARC_OK;
}
void *arc_malloc(size_t size)
{
    if (!g_heap.ready || size == 0u || size > BLK_MAX / 2u) {
        return NULL;
    }
    size_t need = align_up(size + sizeof(uint32_t), HEAP_ALIGN);
    if (need < BLK_MIN) {
        need = BLK_MIN;
    }
    uint32_t ps = arc_arch_irq_save();
    unsigned fl;
    unsigned sl;
    map_search(need, &fl, &sl);
    block_t *b = (fl < FL_COUNT) ? find_suitable(&fl, &sl) : NULL;
    if (b == NULL) {
        g_heap.failed++;
        arc_arch_irq_restore(ps);
        return NULL;
    }
    remove_free(b);
    if (blk_size(b) >= need + BLK_HDR + BLK_MIN) {
        insert_free(split_block(b, need));
    }
    mark_used(b);
    *guard_of(b) = GUARD_WORD;
    g_heap.used += blk_size(b);
    if (g_heap.used > g_heap.peak) {
        g_heap.peak = g_heap.used;
    }
    g_heap.live++;
    g_heap.total++;
    arc_arch_irq_restore(ps);
    return blk_payload(b);
}
void *arc_calloc(size_t count, size_t size)
{
    if (count != 0u && size > (BLK_MAX / 2u) / count) {
        return NULL;
    }
    void *p = arc_malloc(count * size);
    if (p != NULL) {
        memset(p, 0, count * size);
    }
    return p;
}
void arc_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }
    uintptr_t addr = (uintptr_t)ptr;
    if (!g_heap.ready || (addr & (HEAP_ALIGN - 1u)) != 0u || addr < g_heap.start + BLK_HDR ||
        addr >= g_heap.end - BLK_HDR) {
        arc_panic("heap: free of foreign pointer %p", ptr);
    }
    block_t *b = blk_from_payload(ptr);
    if (blk_is_free(b)) {
        arc_panic("heap: double free of %p", ptr);
    }
    if (*guard_of(b) != GUARD_WORD) {
        arc_panic("heap: buffer overflow detected on free of %p", ptr);
    }
    uint32_t ps = arc_arch_irq_save();
    g_heap.used -= blk_size(b);
    g_heap.live--;
    memset(blk_payload(b), POISON_BYTE, blk_size(b));
    mark_free(b);
    b = merge_prev(b);
    b = merge_next(b);
    insert_free(b);
    arc_arch_irq_restore(ps);
}
void arc_heap_get_stats(arc_heap_stats_t *out)
{
    uint32_t ps = arc_arch_irq_save();
    size_t largest = 0u;
    if (g_heap.ready) {
        for (const block_t *b = (const block_t *)g_heap.start; blk_size(b) != 0u; b = blk_next(b)) {
            if (blk_is_free(b) && blk_size(b) > largest) {
                largest = blk_size(b);
            }
        }
    }
    out->arena_bytes = g_heap.arena_bytes;
    out->used_bytes = g_heap.used;
    out->peak_used_bytes = g_heap.peak;
    out->largest_free = largest;
    out->live_allocs = g_heap.live;
    out->total_allocs = g_heap.total;
    out->failed_allocs = g_heap.failed;
    arc_arch_irq_restore(ps);
}
uint32_t arc_heap_check(void)
{
    uint32_t errors = 0u;
    uint32_t free_phys = 0u;
    uint32_t free_listed = 0u;
    if (!g_heap.ready) {
        return 1u;
    }
    uint32_t ps = arc_arch_irq_save();
    const block_t *prev = NULL;
    const block_t *b = (const block_t *)g_heap.start;
    for (;;) {
        if ((uintptr_t)b < g_heap.start || (uintptr_t)b > g_heap.end - BLK_HDR ||
            (blk_size(b) & (HEAP_ALIGN - 1u)) != 0u) {
            errors++;
            break;
        }
        if (b->prev_phys != prev) {
            errors++;
        }
        if (prev != NULL && blk_prev_is_free(b) != blk_is_free(prev)) {
            errors++;
        }
        if (blk_is_free(b)) {
            free_phys++;
            if (prev != NULL && blk_is_free(prev)) {
                errors++;               /* two adjacent free blocks: merge invariant broken */
            }
        } else if (blk_size(b) != 0u && *guard_of(b) != GUARD_WORD) {
            errors++;
        }
        if (blk_size(b) == 0u) {
            if ((uintptr_t)b != g_heap.end - BLK_HDR) {
                errors++;
            }
            break;
        }
        prev = b;
        b = blk_next(b);
    }
    for (unsigned fl = 0u; fl < FL_COUNT; fl++) {
        for (unsigned sl = 0u; sl < SL_COUNT; sl++) {
            const block_t *l = g_heap.bins[fl][sl];
            const block_t *back = NULL;
            bool bit = (g_heap.sl_bitmap[fl] & (1u << sl)) != 0u;
            if (bit != (l != NULL)) {
                errors++;
            }
            while (l != NULL && free_listed <= free_phys + 1u) {
                unsigned f2;
                unsigned s2;
                map_insert(blk_size(l), &f2, &s2);
                if (!blk_is_free(l) || f2 != fl || s2 != sl || links(l)->prev != back) {
                    errors++;
                }
                free_listed++;
                back = l;
                l = links(l)->next;
            }
        }
        if (((g_heap.fl_bitmap >> fl) & 1u) != (g_heap.sl_bitmap[fl] != 0u ? 1u : 0u)) {
            errors++;
        }
    }
    if (free_listed != free_phys) {
        errors++;
    }
    arc_arch_irq_restore(ps);
    return errors;
}
