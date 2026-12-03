/*
 * arc_arch_spill_windows - force every live register window of the calling context onto
 * its stack. Six nested CALL12s rotate the window ring by more than its 16 units, so each
 * live older window collides with a new frame and is written out by the overflow handlers.
 * A function that issues CALL12 must own a 48-byte frame (16 base + 32 extra save area for
 * the registers a4-a11 the overflow handler writes), hence ENTRY a1, 48.
 * Must run with PS.EXCM clear (normal mode); stack usage is about 300 bytes plus the spills.
 */
    .section .text, "ax"
    .literal_position
    .balign 4
    .global arc_arch_spill_windows
    .type   arc_arch_spill_windows, @function
arc_arch_spill_windows:
    entry   a1, 48
    call12  .Lspill1
    retw
    .balign 4
.Lspill1:
    entry   a1, 48
    call12  .Lspill2
    retw
    .balign 4
.Lspill2:
    entry   a1, 48
    call12  .Lspill3
    retw
    .balign 4
.Lspill3:
    entry   a1, 48
    call12  .Lspill4
    retw
    .balign 4
.Lspill4:
    entry   a1, 48
    call12  .Lspill5
    retw
    .balign 4
.Lspill5:
    entry   a1, 48
    call12  .Lspill6
    retw
    .balign 4
.Lspill6:
    entry   a1, 16
    retw
    .size   arc_arch_spill_windows, . - arc_arch_spill_windows
