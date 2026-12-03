#!/usr/bin/env bash
# Run a flash image in Espressif's QEMU. Usage: tools/run_qemu.sh <flash.bin> [extra qemu args]
set -euo pipefail
FLASH="${1:?usage: run_qemu.sh <flash.bin> [qemu args]}"
shift || true
QEMU="${ARC_QEMU:-qemu-system-xtensa}"
exec "$QEMU" -nographic -machine esp32 -m 4M \
  -drive "file=${FLASH},if=mtd,format=raw" "$@"
