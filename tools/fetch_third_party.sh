#!/usr/bin/env bash
# Download vetted third-party sources into third_party/ and verify pinned SHA-256 sums.
set -euo pipefail
cd "$(dirname "$0")/.."
MC_TAG="4.0.2"
MC_BASE="https://raw.githubusercontent.com/LoupVaillant/Monocypher/${MC_TAG}"
DEST="third_party/monocypher"
mkdir -p "$DEST"
fetch() { # path-in-repo local-name sha256
    local out="$DEST/$2"
    [ -f "$out" ] || curl -fsSL -o "$out" "${MC_BASE}/$1"
    echo "$3  $out" | sha256sum -c -
}
fetch src/monocypher.c                  monocypher.c 02174117935699d418443c75a558a287deb06ef8cf7c1adced61d9047d2f323d
fetch src/monocypher.h                  monocypher.h fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3
fetch src/optional/monocypher-ed25519.c monocypher-ed25519.c 97d581639dfa72be08a6d57deb7d79b736be001cb416819cab196d22559d242b
fetch src/optional/monocypher-ed25519.h monocypher-ed25519.h 3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce
fetch LICENCE.md                        LICENCE.md a5781770269d2516e52ba4863f790c10a16da4089a1e81823aee19ff1e9026b0
echo "third_party OK (Monocypher ${MC_TAG}, BSD-2-Clause / CC0)"
