/*
 * Zikriyonium Arc - Xtensa reset/entry code.
 * Entered by the ROM bootloader on the PRO CPU. Establishes a known CPU
 * state (PS, window registers, VECBASE, stack), clears .bss and calls C.
 */
#include <arc/arch/xtensa_defs.h>
    .section .text, "ax"
    .literal_position
    .balign 4
    .global _arc_entry
    .type   _arc_entry, @function
_arc_entry:
    movi    a0, 0                       /* terminate backtraces */
    movi    a2, ARC_PS_BOOT
    wsr.ps  a2
    rsync
    movi    a2, 0
    wsr.intenable a2                    /* no interrupt sources enabled */
    wsr.windowbase a2                   /* window 0 */
    rsync
    movi    a2, 1
    wsr.windowstart a2                  /* only window 0 live */
    rsync
    movi    a2, _vecbase
    wsr.vecbase a2
    isync
    /*
     * Root frame (see kernel/sched/sched.c): keep the top 128 bytes of the stack free and seed
     * the 256 bytes below the root sp with a pointer into that reserve, so spilling the oldest
     * register window never reads an uninitialised "extra save area" pointer.
     */
    movi    a1, _arc_stack_top
    addi    a5, a1, -64                 /* pointer into the reserve */
    addi    a1, a1, -128                /* root sp */
    addi    a2, a1, -256
    mov     a3, a1
2:  s32i    a5, a2, 0
    addi    a2, a2, 4
    bltu    a2, a3, 2b
    movi    a2, _bss_start              /* clear .bss */
    movi    a3, _bss_end
    movi    a4, 0
1:  bgeu    a2, a3, 4f
    s32i    a4, a2, 0
    addi    a2, a2, 4
    j       1b
4:
    call4   ARC_C_ENTRY
3:  j       3b                          /* the C entry never returns */
    .size   _arc_entry, . - _arc_entry
