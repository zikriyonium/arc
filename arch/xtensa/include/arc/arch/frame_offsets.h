#ifndef ARC_ARCH_FRAME_OFFSETS_H
#define ARC_ARCH_FRAME_OFFSETS_H
/* Exception frame layout shared by assembly and C (see frame.h). */
#define ARC_FRAME_A0          0     /* a0..a15 at 4*n */
#define ARC_FRAME_PC          64
#define ARC_FRAME_PS          68
#define ARC_FRAME_SAR         72
#define ARC_FRAME_EXCCAUSE    76
#define ARC_FRAME_EXCVADDR    80
#define ARC_FRAME_VECTOR      84
#define ARC_FRAME_WINDOWBASE  88
#define ARC_FRAME_WINDOWSTART 92
#define ARC_FRAME_LBEG        96
#define ARC_FRAME_LEND        100
#define ARC_FRAME_LCOUNT      104
#define ARC_FRAME_SCOMPARE1   108
#define ARC_FRAME_SIZE        112
/* Vector identifiers stored in the frame. */
#define ARC_VEC_LEVEL2        1
#define ARC_VEC_LEVEL3        2
#define ARC_VEC_LEVEL4        3
#define ARC_VEC_LEVEL5        4
#define ARC_VEC_DEBUG         5
#define ARC_VEC_NMI           6
#define ARC_VEC_KERNEL        7
#define ARC_VEC_USER          8
#define ARC_VEC_DOUBLE        9
#endif /* ARC_ARCH_FRAME_OFFSETS_H */
