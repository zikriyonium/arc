#!/usr/bin/env python3
"""QEMU boot, secure-load and kernel tests for Zikriyonium Arc (ESP32). Each run streams QEMU's console and stops it as soon as the expected text (or a halt) appears,
so a passing test takes seconds instead of waiting for a timeout. Environment:
  ARC_QEMU       path to qemu-system-xtensa (default: from PATH)
  ARC_QEMU_DATA  qemu firmware directory passed as -L (optional)
Toolchain (xtensa-esp32-elf-gcc), esptool and `cryptography` must be available. """
import os
import select
import subprocess
import sys
import tempfile
import time
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TIMEOUT_S = 60
KERNEL_OFFSET = 0x10000
HEADER_SIZE = 192
SELFTEST = "-DARC_BOOT_SELFTEST=1"
KERNEL_UP = "uptime 1 s ("           # printed after every self-test passed
HALTED = "System halted."
def build(build_dir, defs):
    subprocess.run(["make", "-C", ROOT, f"BUILD={build_dir}", f"EXTRA_DEFS={defs}",
 "SENSORS_CFG=tests/qemu/sensors_sim.cfg", "flash-image"],
                   check=True, stdout=subprocess.DEVNULL)
    return os.path.join(ROOT, build_dir)
def run_qemu(flash, until):
    """Run QEMU, collect console output, stop once `until` appears (or on timeout)."""
    cmd = [os.path.join(ROOT, "tools", "run_qemu.sh"), flash]
    data = os.environ.get("ARC_QEMU_DATA")
    if data:
        cmd += ["-L", data]
    proc = subprocess.Popen(cmd, stdout=subprocess.PIPE,
stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
    out = b""
    deadline = time.time() + TIMEOUT_S
    try:
        while time.time() < deadline:
            ready, _, _ = select.select([proc.stdout], [], [], 0.2)
            if ready:
                chunk = os.read(proc.stdout.fileno(), 65536)
                if not chunk:
                    break
                out += chunk
                if until.encode() in out:
                    time.sleep(0.2)             # let the rest of the line arrive
                    ready, _, _ = select.select([proc.stdout], [], [], 0.1)
                    if ready:
                        out += os.read(proc.stdout.fileno(), 65536)
                    break
            elif proc.poll() is not None:
                break
    finally:
        proc.kill()
        proc.wait()
    return out.decode(errors="replace")
def patched_flash(src, tmpdir, name, patch):
    """Copy a flash image and apply patch(bytearray) to it."""
    data = bytearray(open(src, "rb").read())
    patch(data)
    path = os.path.join(tmpdir, name)
    open(path, "wb").write(data)
    return path
def check(name, output, present=(), absent=()):
    bad = [f"missing {n!r}" for n in present if n not in output]
    bad += [f"unexpected {n!r}" for n in absent if n in output]
    if bad:
        print(f"FAIL {name}: {'; '.join(bad)}\n--- output ---\n{output}")
        return False
    print(f"PASS {name}")
    return True
def main():
    ok = True
    good = build("build/test_boot", SELFTEST)
    flash = os.path.join(good, "flash.bin")
    ok &= check("boot+verify+kernel", run_qemu(flash, KERNEL_UP),
                present=["boot stage", "kernel v1 verified", "Zikriyonium Arc", "chip     : ESP32",
                         "windows: PASS", "spill: PASS", "libs: PASS", "tick: PASS",
                         "irq+windows stress: PASS", "heap: PASS",
                         "sched ping-pong: PASS", "sched preemption: PASS",
                         "sched priority-inheritance: PASS", "sched timeouts: PASS",
                         "sched sleep: PASS", "sched stress: PASS", "sched reaper: PASS",
 "svc queue: PASS", "svc isr-context: PASS", "svc events: PASS",
 "svc timers: PASS", "svc watchdog: PASS", "svc reaper: PASS", "sensors: PASS",
                         "kernel: idle", KERNEL_UP],
                absent=["ARC PANIC"])
    with tempfile.TemporaryDirectory() as tmp:
        def flip_payload(d):
            d[KERNEL_OFFSET + HEADER_SIZE + 100] ^= 0x01
        def flip_header(d):
            d[KERNEL_OFFSET + 12] ^= 0x01          # image_version, inside the signed region
        def flip_signature(d):
            d[KERNEL_OFFSET + 130] ^= 0x01
        def blank_kernel(d):
            d[KERNEL_OFFSET:KERNEL_OFFSET + 0x4000] = b"\xff" * 0x4000
        cases = [
            ("tampered payload is rejected", flip_payload, "payload hash mismatch"),
            ("tampered header is rejected", flip_header, "signature invalid"),
            ("corrupted signature is rejected", flip_signature, "signature invalid"),
            ("blank kernel slot is rejected", blank_kernel, "no kernel image found"),
        ]
        for name, patch, expect in cases:
            out = run_qemu(patched_flash(flash, tmp, "t.bin", patch), HALTED)
            ok &= check(name, out, present=[expect, "kernel image rejected", HALTED],
                        absent=["jumping to kernel", "kernel: idle"])
        # Kernel signed with a different key must be rejected by this boot stage.
        other = os.path.join(tmp, "other")
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "arc_keygen.py"), "gen",
                        "--out", other], check=True, stdout=subprocess.DEVNULL)
        forged = os.path.join(tmp, "forged.arcimg")
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "arc_mkimage.py"),
                        os.path.join(good, "kernel", "arc_kernel.elf"), "-- key", other + ".key",
                        "--version", "1", "-o", forged], check=True,
stdout=subprocess.DEVNULL)
        blob = open(forged, "rb").read()
        def put_forged(d):
            d[KERNEL_OFFSET:KERNEL_OFFSET + len(blob)] = blob
        out = run_qemu(patched_flash(flash, tmp, "f.bin", put_forged), HALTED)
        ok &= check("image signed with foreign key is rejected", out,
                    present=["signature invalid", HALTED], absent=["jumping to kernel"])
    fault = build("build/test_fault", SELFTEST + " -DARC_BOOT_FAULT_TEST=1")
    ok &= check("kernel panic path", run_qemu(os.path.join(fault, "flash.bin"), HALTED),
                present=["ARC PANIC: UserException (cause 0: IllegalInstruction)", HALTED])
    return 0 if ok else 1
if __name__ == "__main__":
    sys.exit(main())
