#ifndef ARC_ARCH_FRAME_H
#define ARC_ARCH_FRAME_H
#include <arc/arch/frame_offsets.h>
#include <arc/compiler.h>
#include <stddef.h>
#include <stdint.h>
typedef struct arc_exc_frame {
    uint32_t a[16];
    uint32_t pc;
    uint32_t ps;
    uint32_t sar;
    uint32_t exccause;
    uint32_t excvaddr;
    uint32_t vector;
    uint32_t windowbase;
    uint32_t windowstart;
    uint32_t lbeg;
    uint32_t lend;
    uint32_t lcount;
    uint32_t scompare1;
} arc_exc_frame_t;
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, pc) == ARC_FRAME_PC, "frame pc offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, ps) == ARC_FRAME_PS, "frame ps offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, sar) == ARC_FRAME_SAR, "frame sar offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, exccause) == ARC_FRAME_EXCCAUSE, "frame exccause offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, excvaddr) == ARC_FRAME_EXCVADDR, "frame excvaddr offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, vector) == ARC_FRAME_VECTOR, "frame vector offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, windowbase) == ARC_FRAME_WINDOWBASE, "frame windowbase offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, windowstart) == ARC_FRAME_WINDOWSTART, "frame windowstart offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, lbeg) == ARC_FRAME_LBEG, "frame lbeg offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, lend) == ARC_FRAME_LEND, "frame lend offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, lcount) == ARC_FRAME_LCOUNT, "frame lcount offset");
ARC_STATIC_ASSERT(offsetof(arc_exc_frame_t, scompare1) == ARC_FRAME_SCOMPARE1, "frame scompare1 offset");
ARC_STATIC_ASSERT(sizeof(arc_exc_frame_t) == ARC_FRAME_SIZE, "frame size");
#endif /* ARC_ARCH_FRAME_H */
