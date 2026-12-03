#ifndef ARC_ARCH_XTENSA_DEFS_H
#define ARC_ARCH_XTENSA_DEFS_H
/* Processor State (PS) register fields. Usable from C and assembly. */
#define ARC_PS_INTLEVEL_MASK  0x0000000F
#define ARC_PS_EXCM           0x00000010
#define ARC_PS_UM             0x00000020
#define ARC_PS_WOE            0x00040000
/* Boot PS: windowed ABI on, user vector mode, interrupt level 3 (EXCM level).
*/
#define ARC_PS_BOOT           (ARC_PS_WOE | ARC_PS_UM | 3)
/* PS while a level-1 interrupt handler runs in C: windows on, EXCM clear, level-1 masked. */
#define ARC_PS_IRQ_HANDLER    (ARC_PS_WOE | ARC_PS_UM | 1)
/* ESP32 CPU interrupt lines (see Xtensa core configuration). */
#define ARC_ARCH_IRQ_COUNT        32
#define ARC_ARCH_IRQ_LEVEL1_MASK  0x000637FFu   /* lines handled by the level-1 vector */
#define ARC_ARCH_IRQ_TIMER0       6             /* CCOMPARE0, level 1 */
#define ARC_ARCH_IRQ_SOFTWARE     7             /* software interrupt, level 1 */
#endif /* ARC_ARCH_XTENSA_DEFS_H */
