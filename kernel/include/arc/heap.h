#ifndef ARC_HEAP_H
#define ARC_HEAP_H
#include <arc/types.h>
/*
 * Kernel heap: two-level segregated-fit allocator (TLSF algorithm).
 *  - malloc/free are O(1) with a bounded worst case (no searching, no loops over blocks)
 *  - adjacent free blocks are merged immediately
 *  - every allocation is followed by a guard word; free() detects overflow, double free
 *    and foreign pointers and panics instead of corrupting memory
 *  - freed memory is overwritten, so secrets do not linger
 * Allocation is protected by masking interrupts for the (short, bounded) operation.
 */
typedef struct {
    size_t arena_bytes;     /* payload capacity of the arena */
    size_t used_bytes;      /* payload bytes currently allocated (incl. guards)
*/
    size_t peak_used_bytes; /* high-water mark of used_bytes */
    size_t largest_free;    /* biggest single block that can still be allocated
*/
    uint32_t live_allocs;
    uint32_t total_allocs;
    uint32_t failed_allocs;
} arc_heap_stats_t;
/* Hand the allocator a RAM region. Call once, before any arc_malloc. */
arc_status_t arc_heap_init(void *mem, size_t bytes);
void *arc_malloc(size_t size);
void *arc_calloc(size_t count, size_t size);
void  arc_free(void *ptr);
void arc_heap_get_stats(arc_heap_stats_t *out);
/* Walk and validate the whole heap and its free lists. Returns the number of problems (0 = healthy). */
uint32_t arc_heap_check(void);
#endif /* ARC_HEAP_H */
