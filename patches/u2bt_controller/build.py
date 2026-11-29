#!/usr/bin/env python3
"""Build the Xbox Elite Series 2 (Bluetooth Classic) patch for the Ultimate 2
Bluetooth controller (type 97, YC3121-L), on top of stock public v2.01.

Compiles patches/u2bt_controller/ (elite.c, hooks.S, link.ld) with arm-none-eabi-gcc,
optionally exports a redistribution-safe JSON patch (zero proprietary 8BitDo bytes)
to dist/u2bt-controller-v2.01-elite.patch.json, and/or writes a flashable section-1 .dat.

Usage:
    python3 patches/u2bt_controller/build.py --fetch \
        --export-patch dist/u2bt-controller-v2.01-elite.patch.json
    python3 patches/u2bt_controller/build.py --base backups/u2bt-controller-stock-v2.01.dat \
        -o /tmp/u2bt-elite.dat
"""

from __future__ import annotations

import argparse
import json
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "tools"))
import u2bt_ctrl_patch as cp  # noqa: E402
import u2bt_ctrl_repack as rp  # noqa: E402

DEFAULT_CACHE = ROOT / "backups" / "u2bt-controller-stock-v2.01.dat"

CC = [
    "arm-none-eabi-gcc", "-mcpu=cortex-m0", "-mthumb", "-Os", "-ffreestanding",
    "-fno-builtin", "-nostdlib", "-ffunction-sections", "-fno-common",
    "-Wall", "-Wextra", "-Werror",
]


def thumb_bl(src: int, dst: int) -> bytes:
    off = (dst & ~1) - (src + 4)
    if not -(1 << 22) <= off < (1 << 22):
        raise ValueError("bl out of range")
    off = (off >> 1) & 0x3FFFFF
    hi = 0xF000 | (off >> 11)
    lo = 0xF800 | (off & 0x7FF)
    return struct.pack("<HH", hi, lo)


def compile_cave(work: Path) -> tuple[bytes, dict[str, int]]:
    objs = []
    for src in ("elite.c", "hooks.S"):
        o = work / (src + ".o")
        subprocess.run(CC + ["-c", str(SRC / src), "-o", str(o)], check=True)
        objs.append(str(o))
    elf = work / "elite.elf"
    subprocess.run(["arm-none-eabi-ld", "-T", str(SRC / "link.ld"), "-o", str(elf), *objs],
                   check=True)
    binf = work / "elite.bin"
    subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", "-j", ".cave", str(elf), str(binf)],
                   check=True)
    syms: dict[str, int] = {}
    out = subprocess.run(["arm-none-eabi-nm", str(elf)], check=True,
                         capture_output=True, text=True).stdout
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 3:
            syms[parts[2]] = int(parts[0], 16)
    return binf.read_bytes(), syms


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    src_g = ap.add_mutually_exclusive_group(required=True)
    src_g.add_argument("--fetch", action="store_true",
                       help="fetch stock public v2.01 from 8BitDo API (cached under backups/)")
    src_g.add_argument("--base", type=Path, help="local stock type 97 v2.01 .dat")
    ap.add_argument("--export-patch", type=Path,
                    help="write redistribution-safe JSON patch (e.g. dist/u2bt-controller-v2.01-elite.patch.json)")
    ap.add_argument("-o", "--output", type=Path, help="write repacked section-1 .dat")
    ap.add_argument("--app-out", type=Path, help="also write patched plaintext app")
    a = ap.parse_args()

    raw = cp.fetch_public_201(cache_path=DEFAULT_CACHE) if a.fetch else cp.load_stock_dat(a.base)
    stock_app = cp.validate_stock_dat(raw)
    app = bytearray(stock_app)

    with tempfile.TemporaryDirectory() as td:
        cave, syms = compile_cave(Path(td))
    print(f"cave: {len(cave)} bytes at {cp.CAVE:#010x}")
    for s in ("elite_bt_mode", "elite_boot_select", "elite_tick_select",
              "elite_keep_reboot", "elite_build", "elite_name"):
        print(f"  {s} = {syms[s]:#010x}")

    # Input stock app is already SHA-256 pinned by validate_stock_dat(), so no
    # stock instruction preimages need to be embedded here or in the JSON patch.
    hook_specs = [
        (0x0101F250, thumb_bl(0x0101F250, syms["elite_bt_mode"]),
         "selector: BT -> mode 0/3"),
        (0x0102A5CC, thumb_bl(0x0102A5CC, syms["elite_boot_select"]),
         "boot: one-shot Elite token + select"),
        (0x01023CB8, thumb_bl(0x01023CB8, syms["elite_tick_select"]),
         "main loop: power-on X window"),
        (0x01028BBC, thumb_bl(0x01028BBC, syms["elite_keep_reboot"]),
         "reconnect retry: keep Elite across reboot"),
        (0x0101C432, thumb_bl(0x0101C432, syms["elite_keep_reboot"]),
         "pair button: keep Elite across reboot"),
        (0x01023B80, bytes.fromhex("0328"),
         "pair button: enable in mode 3 (replaces unused mode 1)"),
        (0x01027074, thumb_bl(0x01027074, syms["elite_build"]),
         "mode 3 input builder"),
        (0x010270BC, bytes.fromhex("2822"),
         "mode 3 report length 17 -> 40"),
        (0x01028CB6, thumb_bl(0x01028CB6, syms["elite_name"]),
         "mode 3 Bluetooth name"),
    ]

    print("patches:")
    for addr, new, what in hook_specs:
        cp.apply_patch_bytes(app, addr, new, what, expected_len=len(new))
        print(f"  {addr:#010x} {what}")

    o = cp.SDP_ADDR - cp.BASE
    sdp = cp.build_sdp(bytes(stock_app[o:o + cp.SDP_LEN]), cp.REPORT1)
    delta = len(sdp) - cp.SDP_LEN
    cave_padded = cave + b"\xff" * (-len(cave) % 4)
    sdp_addr = cp.CAVE + len(cave_padded)
    cave_full = cave_padded + sdp
    print(f"  SDP blob: {len(sdp):#x} bytes at {sdp_addr:#010x} (stock {cp.SDP_LEN:#x})")

    cp.apply_patch_bytes(
        app, cp.SDP_PTR_LIT, struct.pack("<I", sdp_addr),
        "mode 3 SDP pointer -> cave copy",
        expected_len=4, old=struct.pack("<I", cp.SDP_ADDR),
    )
    if not 0 <= 0xB0 + delta <= 0xFF:
        sys.exit("SDP length change does not fit adds imm8")
    for a_ in cp.SDP_LEN_ADDS:
        cp.apply_patch_bytes(
            app, a_, bytes((0xB0 + delta, 0x31)),
            f"mode 3 SDP length {cp.SDP_LEN:#x} -> {len(sdp):#x}",
            expected_len=2, old=bytes((0xB0, 0x31)),
        )

    app += cave_full
    app += b"\xff" * (-len(app) % rp.BLOCK_BYTES)
    if len(app) > rp.MAX_APP_LEN:
        sys.exit("patched application too large")

    patched_app = bytes(app)
    out_dat = rp.build(raw, patched_app)
    print(f"app {len(patched_app):#x} bytes, sha256 {cp.sha256(patched_app)}")

    if a.export_patch:
        doc = {
            "format": cp.PATCH_FORMAT,
            "target": "8BitDo Ultimate 2 Bluetooth Controller (type 97, YC3121-L, v2.01)",
            "base_dat_sha256": cp.STOCK_DAT_SHA256,
            "base_app_sha256": cp.STOCK_APP_SHA256,
            "patched_app_len": len(patched_app),
            "patched_app_sha256": cp.sha256(patched_app),
            "cave_addr": cp.CAVE,
            "cave_hex": cave.hex(),
            "report1_hex": cp.REPORT1.hex(),
            "patches": [
                {
                    "addr": f"{addr:#010x}",
                    "len": len(new),
                    "new_hex": new.hex(),
                    "what": what,
                }
                for addr, new, what in hook_specs
            ],
        }
        cp.atomic_write_bytes(a.export_patch, (json.dumps(doc, indent=2) + "\n").encode("utf-8"))
        # Self-check: applying the exported JSON patch onto stock must reproduce out_dat identically.
        rt_dat, rt_app = cp.apply_patch_file(raw, a.export_patch)
        if rt_app != patched_app or rt_dat != out_dat:
            sys.exit("SELF-TEST FAILED: JSON patch round-trip mismatch")
        print(f"wrote {a.export_patch} (round-trip verified)")

    if a.output:
        cp.atomic_write_bytes(a.output, out_dat)
        print(f"wrote {a.output} ({len(out_dat)} bytes)")
    if a.app_out:
        cp.atomic_write_bytes(a.app_out, patched_app)
        print(f"wrote {a.app_out} ({len(patched_app)} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
