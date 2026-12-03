#!/usr/bin/env python3
"""Build a signed Zikriyonium Arc image (ARCK) from a linked ELF.
  arc_mkimage.py kernel.elf --key keys/arc_dev.key --version 1 -o arc_kernel.arcimg
Layout and rules: see boot/image.h. Every PT_LOAD segment with file content becomes an
image segment; sizes are padded to a multiple of 4. .bss is not stored (zeroed at entry).
"""
import argparse
import hashlib
import struct
import sys
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
MAGIC = 0x4B435241
FORMAT_VERSION = 1
HEADER_SIZE = 192
SIGNED_BYTES = 128
MAX_SEGMENTS = 4
PT_LOAD = 1
def read_elf(path):
    d = open(path, "rb").read()
    if d[:4] != b"\x7fELF" or d[4] != 1 or d[5] != 1:
        sys.exit(f"{path}: not a 32-bit little-endian ELF")
    entry, phoff = struct.unpack_from("<II", d, 24)
    phentsize, phnum = struct.unpack_from("<HH", d, 42)
    segs = []
    for i in range(phnum):
        p_type, p_off, p_vaddr, _pa, p_filesz, _ms, _fl, _al = struct.unpack_from(
            "<8I", d, phoff + i * phentsize)
        if p_type == PT_LOAD and p_filesz > 0:
            data = d[p_off:p_off + p_filesz]
            data += b"\x00" * (-len(data) % 4)
            segs.append((p_vaddr, data))
    if not segs:
        sys.exit("no loadable segments in ELF")
    if len(segs) > MAX_SEGMENTS:
        sys.exit(f"{len(segs)} segments, limit is {MAX_SEGMENTS}")
    return entry, segs
def main():
    ap = argparse.ArgumentParser(description=__doc__,
formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("elf")
    ap.add_argument("--key", required=True, help="signing key file (hex seed)")
    ap.add_argument("--version", type=int, required=True, help="monotonic image version")
    ap.add_argument("-o", "--output", required=True)
    a = ap.parse_args()
    entry, segs = read_elf(a.elf)
    payload = b"".join(data for _addr, data in segs)
    head = struct.pack("<IHHIIIII", MAGIC, FORMAT_VERSION, HEADER_SIZE, 0, a.version,
                       entry, len(payload), len(segs))
    table = b"".join(struct.pack("<II", addr, len(data)) for addr, data in segs)
    table += b"\x00" * (MAX_SEGMENTS * 8 - len(table))
    signed = head + table + hashlib.sha512(payload).digest() + b"\x00" * 4
    assert len(signed) == SIGNED_BYTES, len(signed)
    seed = bytes.fromhex(open(a.key).read().strip())
    sig = Ed25519PrivateKey.from_private_bytes(seed).sign(signed)
    image = signed + sig + payload
    assert len(image) == HEADER_SIZE + len(payload)
    with open(a.output, "wb") as f:
        f.write(image)
    print(f"{a.output}: v{a.version}, entry 0x{entry:08x}, "
          f"{len(segs)} segments, {len(payload)} payload bytes")
if __name__ == "__main__":
    main()
