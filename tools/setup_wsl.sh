#!/usr/bin/env bash
# One-time toolchain setup for WSL2 (Ubuntu). Verifies downloads with SHA-256.
set -euo pipefail

TC_VER="esp-14.2.0_20241119"
TC_FILE="xtensa-esp-elf-14.2.0_20241119-x86_64-linux-gnu.tar.xz"
TC_URL="https://github.com/espressif/crosstool-NG/releases/download/${TC_VER}/${TC_FILE}"
TC_SHA256="e3e6dcf3d275c3c9ab0e4c8a9d93fd10e7efc035d435460576c9d95b4140c676"

Q_FILE="qemu-xtensa-softmmu-esp_develop_9.2.2_20250817-x86_64-linux-gnu.tar.xz"
Q_URL="https://github.com/espressif/qemu/releases/download/esp-develop-9.2.2-20250817/${Q_FILE}"
Q_SHA256="588bfaccd0f929650655d10a580f020c6ba9c131712d8fa519280081b8d126eb"

DEST="${ARC_TOOLS:-$HOME/arc-tools}"
mkdir -p "$DEST"
cd "$DEST"

sudo apt-get update -q
sudo apt-get install -y -q build-essential git python3 python3-pip libslirp0 libpixman-1-0 libglib2.0-0
python3 -m pip install --user --break-system-packages esptool pyserial cryptography

fetch() { # url file sha256
    [ -f "$2" ] || curl -fL -o "$2" "$1"
    echo "$3  $2" | sha256sum -c -
}

fetch "$TC_URL" "$TC_FILE" "$TC_SHA256"
fetch "$Q_URL"  "$Q_FILE"  "$Q_SHA256"
tar xf "$TC_FILE"
mkdir -p qemu && tar xf "$Q_FILE" -C qemu --strip-components=0

cat <<MSG
Done. Add these lines to ~/.bashrc:
  export PATH="$DEST/xtensa-esp-elf/bin:\$HOME/.local/bin:\$PATH"
  export ARC_QEMU="$DEST/qemu/qemu/bin/qemu-system-xtensa"
  export ARC_QEMU_DATA="$DEST/qemu/qemu/share/qemu"
MSG
