# Boot flow (ESP32)
Flash layout: `0x1000` boot stage (ESP image, loaded by the chip ROM) - `0x10000` signed kernel image (ARCK).
1. Chip ROM loads the boot stage into IRAM/DRAM (0x40080000 / 0x3FFB0000) and jumps to `_arc_entry`.
2. `_arc_entry` (arch/xtensa/src/boot_entry.S) sets PS, windows, VECBASE, stack, clears .bss, calls `arc_boot_main`.
3. `arc_boot_main` (boot/arc_boot.c) calls `arc_image_load` (boot/image_loader.c):
   header read -> Ed25519 signature check -> version/layout validation -> streamed SHA-512 while copying the
   payload into the kernel RAM window -> hash compare. Any failure wipes the window and panics (halt).
4. On success it jumps to the kernel entry (0x40090000 window). `_arc_entry` runs again for the kernel image,
   then `arc_kernel_entry` prints the banner, runs optional self-tests and enters `arc_kernel_main`.
5. A fatal exception in either image lands in vectors.S, which prints a full register report.
## Memory map (ESP32)
| Region | Address / size | Owner |
|---|---|---|
| IRAM | 0x40080000, 64 KiB | boot stage (vectors + code) |
| DRAM | 0x3FFB0000, 64 KiB | boot stage (rodata, data, bss, 12 KiB stack) | | IRAM | 0x40090000, 64 KiB | kernel image code |
| DRAM | 0x3FFC0000, 128 KiB | kernel image data, bss, 8 KiB stack |
## Image format
See `boot/image.h` (192-byte header, Ed25519 over the first 128 bytes, which contain the payload SHA-512).
## Trust model - what this stage does NOT yet give you
The boot stage itself is not authenticated by the chip. Anyone who can write flash can replace it and skip the
check. The hardware root of trust (Secure Boot v2 + flash encryption, eFuse-burned keys) is the next stage;
until then this protects against corrupted/foreign kernel images, not against an attacker with flash access.
The signing key (`keys/arc_dev.key`) is a development key; release keys must live offline.
