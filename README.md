# Zikriyonium Arc

Operating system for ZEAIPC AI/IoT devices. Stage: ESP32 (WROOM-32) two-stage
secure load, verified in QEMU.

## Setup (WSL2 Ubuntu on Windows 11), once
```
tools/setup_wsl.sh         # toolchain + QEMU (checksum verified)
tools/fetch_third_party.sh # Monocypher (Ed25519/SHA-512), checksum verified
```

## Build and test
```
make EXTRA_DEFS="-DARC_BOOT_SELFTEST=1" flash-image # first run creates keys/arc_dev.key
make run-qemu EXTRA_DEFS="-DARC_BOOT_SELFTEST=1"
make test
```

## Flash a real board (Windows PowerShell)
```
python -m pip install esptool pyserial
.\tools\flash.ps1 -Port COM5 -Monitor
```

Expected UART (115200 8N1): `boot stage`, `kernel v1 verified`, banner,
`windows: PASS`, `kernel: idle`.
Compare `base mac` with `python -m esptool read-mac`.
