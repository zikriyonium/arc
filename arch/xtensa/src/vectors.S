/*
 * Zikriyonium Arc - Xtensa vector table (LX6, ESP32) and fatal exception entry.
 *
 * Window overflow/underflow vectors are fully functional. Level-1 interrupts
 * (EXCCAUSE 4 on the User vector) are dispatched to C; every other exception
 * and every high-priority vector funnels into a register dump and panic.
 */
#include <arc/arch/frame_offsets.h>
#include <arc/arch/xtensa_defs.h>
    .section .vectors, "ax"
    .balign 0x400
    .global _vecbase
_vecbase:
    .begin no-transform
    .org    0x000
_WindowOverflow4:
    s32e    a0, a5, -16
    s32e    a1, a5, -12
    s32e    a2, a5, -8
    s32e    a3, a5, -4
    rfwo
    .org    0x040
_WindowUnderflow4:
    l32e    a0, a5, -16
    l32e    a1, a5, -12
    l32e    a2, a5, -8
    l32e    a3, a5, -4
    rfwu
    .org    0x080
_WindowOverflow8:
    s32e    a0, a9, -16
    l32e    a0, a1, -12
    s32e    a1, a9, -12
    s32e    a2, a9, -8
    s32e    a3, a9, -4
    s32e    a4, a0, -32
    s32e    a5, a0, -28
    s32e    a6, a0, -24
    s32e    a7, a0, -20
    rfwo
    .org    0x0C0
_WindowUnderflow8:
    l32e    a0, a9, -16
    l32e    a1, a9, -12
    l32e    a2, a9, -8
    l32e    a7, a1, -12
    l32e    a3, a9, -4
    l32e    a4, a7, -32
    l32e    a5, a7, -28
    l32e    a6, a7, -24
    l32e    a7, a7, -20
    rfwu
    .org    0x100
_WindowOverflow12:
    s32e    a0,  a13, -16
    l32e    a0,  a1,  -12
    s32e    a1,  a13, -12
    s32e    a2,  a13, -8
    s32e    a3,  a13, -4
    s32e    a4,  a0,  -48
    s32e    a5,  a0,  -44
    s32e    a6,  a0,  -40
    s32e    a7,  a0,  -36
    s32e    a8,  a0,  -32
    s32e    a9,  a0,  -28
    s32e    a10, a0,  -24
    s32e    a11, a0,  -20
    rfwo
    .org    0x140
_WindowUnderflow12:
    l32e    a0,  a13, -16
    l32e    a1,  a13, -12
    l32e    a2,  a13, -8
    l32e    a11, a1,  -12
    l32e    a3,  a13, -4
    l32e    a4,  a11, -48
    l32e    a5,  a11, -44
    l32e    a6,  a11, -40
    l32e    a7,  a11, -36
    l32e    a8,  a11, -32
    l32e    a9,  a11, -28
    l32e    a10, a11, -24
    l32e    a11, a11, -20
    rfwu
    .org    0x180
_Level2Vector:
    wsr.excsave2 a0
    j       _arc_exc_level2
    .org    0x1C0
_Level3Vector:
    wsr.excsave3 a0
    j       _arc_exc_level3
    .org    0x200
_Level4Vector:
    wsr.excsave4 a0
    j       _arc_exc_level4
    .org    0x240
_Level5Vector:
    wsr.excsave5 a0
    j       _arc_exc_level5
    .org    0x280
_DebugExceptionVector:
    wsr.excsave6 a0
    j       _arc_exc_debug
    .org    0x2C0
_NMIExceptionVector:
    wsr.excsave7 a0
    j       _arc_exc_nmi
    .org    0x300
_KernelExceptionVector:
    wsr.excsave1 a0
    j       _arc_exc_kernel
    .org    0x340
_UserExceptionVector:
    wsr.excsave1 a0
    j       _arc_exc_user
    .org    0x3C0
_DoubleExceptionVector:
    wsr.excsave1 a0
    j       _arc_exc_double
    .org    0x400
    .end no-transform
/*
 * Shared register save/restore. a0 must hold the frame address.
 */
    .macro ARC_SAVE_GPRS
    s32i    a1,  a0, 4
    s32i    a2,  a0, 8
    s32i    a3,  a0, 12
    s32i    a4,  a0, 16
    s32i    a5,  a0, 20
    s32i    a6,  a0, 24
    s32i    a7,  a0, 28
    s32i    a8,  a0, 32
    s32i    a9,  a0, 36
    s32i    a10, a0, 40
    s32i    a11, a0, 44
    s32i    a12, a0, 48
    s32i    a13, a0, 52
    s32i    a14, a0, 56
    s32i    a15, a0, 60
    .endm
    .macro ARC_LOAD_GPRS
    l32i    a1,  a0, 4
    l32i    a2,  a0, 8
    l32i    a3,  a0, 12
    l32i    a4,  a0, 16
    l32i    a5,  a0, 20
    l32i    a6,  a0, 24
    l32i    a7,  a0, 28
    l32i    a8,  a0, 32
    l32i    a9,  a0, 36
    l32i    a10, a0, 40
    l32i    a11, a0, 44
    l32i    a12, a0, 48
    l32i    a13, a0, 52
    l32i    a14, a0, 56
    l32i    a15, a0, 60
    .endm
/* Loop registers and SCOMPARE1 are live state of compiled code: save them too.
*/
    .macro ARC_SAVE_SPECIAL
    rsr.lbeg    a2
    s32i    a2,  a0, ARC_FRAME_LBEG
    rsr.lend    a2
    s32i    a2,  a0, ARC_FRAME_LEND
    rsr.lcount  a2
    s32i    a2,  a0, ARC_FRAME_LCOUNT
    rsr.scompare1 a2
    s32i    a2,  a0, ARC_FRAME_SCOMPARE1
    .endm
/*
 * Fatal register capture. Runs with PS.EXCM set, so it uses no windowed calls and
 * no stack: it saves the complete state of the faulting window into a static
 * frame, then moves to a dedicated panic stack.
 */
    .section .text, "ax"
    .literal_position
    .balign 4
    .macro ARC_EXC_CAPTURE label, lvl, id, epc, ps
\label:
    movi    a0, _arc_early_frame
    ARC_SAVE_GPRS
    rsr.excsave\lvl a2
    s32i    a2,  a0, ARC_FRAME_A0
    rsr.\epc a2
    s32i    a2,  a0, ARC_FRAME_PC
    rsr.\ps a2
    s32i    a2,  a0, ARC_FRAME_PS
    rsr.sar a2
    s32i    a2,  a0, ARC_FRAME_SAR
    rsr.exccause a2
    s32i    a2,  a0, ARC_FRAME_EXCCAUSE
    rsr.excvaddr a2
    s32i    a2,  a0, ARC_FRAME_EXCVADDR
    movi    a2, \id
    s32i    a2,  a0, ARC_FRAME_VECTOR
    rsr.windowbase a2
    s32i    a2,  a0, ARC_FRAME_WINDOWBASE
    rsr.windowstart a2
    s32i    a2,  a0, ARC_FRAME_WINDOWSTART
    ARC_SAVE_SPECIAL
    j       _arc_panic_common
    .endm
    ARC_EXC_CAPTURE _arc_exc_level2, 2, ARC_VEC_LEVEL2, epc2, eps2
    ARC_EXC_CAPTURE _arc_exc_level3, 3, ARC_VEC_LEVEL3, epc3, eps3
    ARC_EXC_CAPTURE _arc_exc_level4, 4, ARC_VEC_LEVEL4, epc4, eps4
    ARC_EXC_CAPTURE _arc_exc_level5, 5, ARC_VEC_LEVEL5, epc5, eps5
    ARC_EXC_CAPTURE _arc_exc_debug,  6, ARC_VEC_DEBUG,  epc6, eps6
    ARC_EXC_CAPTURE _arc_exc_nmi,    7, ARC_VEC_NMI,    epc7, eps7
    ARC_EXC_CAPTURE _arc_exc_kernel, 1, ARC_VEC_KERNEL, epc1, ps
    ARC_EXC_CAPTURE _arc_exc_user_fault, 1, ARC_VEC_USER, epc1, ps
    ARC_EXC_CAPTURE _arc_exc_double, 1, ARC_VEC_DOUBLE, depc, ps
    .balign 4
_arc_panic_common:
    movi    a1, _arc_panic_stack_top
    movi    a0, 0
    movi    a2, ARC_PS_BOOT             /* EXCM cleared, windowed calls allowed
*/
    wsr.ps  a2
    rsync
    movi    a2, 0
    wsr.intenable a2
    rsr.windowbase a2                   /* make only the current window live */
    ssl     a2
    movi    a3, 1
    sll     a3, a3
    wsr.windowstart a3
    rsync
    movi    a6, _arc_early_frame
    call4   arc_exception_c
1:  j       1b
/*
 * User exception vector body: level-1 interrupts and syscalls run C code and may switch
 * tasks; everything else is fatal.
 */
    .balign 4
_arc_exc_user:
    rsr.exccause a0
    beqi    a0, 4, _arc_irq_level1      /* EXCCAUSE 4 = Level1Interrupt */
    beqi    a0, 1, _arc_syscall         /* EXCCAUSE 1 = SYSCALL (voluntary task switch) */
    j       _arc_exc_user_fault
/*
 * Switchable context entry/exit (level-1 interrupt and syscall).
 *
 * The interrupted context (a0-a15, PC, PS, SAR, loop regs, SCOMPARE1) is saved into the
 * frame the global arc_cur_frame points at - the running task's own frame. The C dispatcher
 * is entered with call4, exactly as if the interrupted code had called it: it gets a fresh
 * register window and its frame is allocated below the interrupted a1, which is never
 * modified, so window spills of the interrupted code stay correct. Handlers therefore run
 * on the interrupted task's stack. PS.EXCM is cleared first so windows overflow/underflow
 * normally while C runs.
 *
 * The dispatcher returns 1 when it changed arc_cur_frame (after spilling the outgoing
 * task's windows to its stack). Then only the current window is declared live, and the
 * incoming task's frame is restored: its older call frames come back from its own stack
 * through normal window-underflow exceptions.
 */
    .macro ARC_SWITCHABLE label, dispatch, pc_adjust
    .balign 4
\label:
    movi    a0, arc_cur_frame
    l32i    a0, a0, 0                   /* frame of the running task */
    ARC_SAVE_GPRS
    rsr.excsave1 a2
    s32i    a2,  a0, ARC_FRAME_A0
    rsr.epc1 a2
    addi    a2, a2, \pc_adjust          /* syscall: resume after the instruction */
    s32i    a2,  a0, ARC_FRAME_PC
    rsr.ps  a2
    s32i    a2,  a0, ARC_FRAME_PS
    rsr.sar a2
    s32i    a2,  a0, ARC_FRAME_SAR
    ARC_SAVE_SPECIAL
    movi    a2, ARC_PS_IRQ_HANDLER      /* EXCM clear, windows on, level 1 masked */
    wsr.ps  a2
    rsync
    call4   \dispatch                   /* result in a6: 1 = another task is now current */
    beqz    a6, 1f
    rsr.windowbase a2                   /* switched: only the current window is live */
    ssl     a2
    movi    a3, 1
    sll     a3, a3
    wsr.windowstart a3
    rsync
1:  movi    a0, arc_cur_frame           /* frame of the (possibly new) running task */
    l32i    a0, a0, 0
    l32i    a2,  a0, ARC_FRAME_PS
    movi    a3, ARC_PS_EXCM
    or      a2, a2, a3
    wsr.ps  a2                          /* EXCM set again, task's own INTLEVEL/UM/WOE */
    rsync
    l32i    a2,  a0, ARC_FRAME_PC
    wsr.epc1 a2
    l32i    a2,  a0, ARC_FRAME_SAR
    wsr.sar a2
    l32i    a2,  a0, ARC_FRAME_LBEG
    wsr.lbeg a2
    l32i    a2,  a0, ARC_FRAME_LEND
    wsr.lend a2
    l32i    a2,  a0, ARC_FRAME_LCOUNT
    wsr.lcount a2
    l32i    a2,  a0, ARC_FRAME_SCOMPARE1
    wsr.scompare1 a2
    ARC_LOAD_GPRS
    l32i    a0,  a0, ARC_FRAME_A0
    rfe
    .endm
    ARC_SWITCHABLE _arc_irq_level1, arc_irq_dispatch, 0
    ARC_SWITCHABLE _arc_syscall, arc_syscall_dispatch, 3
    .section .data
    .balign 4
    .global arc_cur_frame
arc_cur_frame:
    .word   _arc_irq_frame              /* the scheduler repoints this at the running task */
    .section .bss
    .balign 16
    .global _arc_early_frame
_arc_early_frame:
    .space  ARC_FRAME_SIZE
    .balign 16
_arc_irq_frame:
    .space  ARC_FRAME_SIZE
    .balign 16
_arc_panic_stack:
    .space  4096
_arc_panic_stack_top:
