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


PROFILES = {
    "elite": {
        "cflags": [],
        "report1": cp.REPORT1,
        "pnp_pid": cp.PNP_PID_ELITE,
        "report_len": 40,   # HIDP 0xa1 + report ID 0x01 + 38 data bytes
        "report2_ac_home": False,
    },
    "one-s": {
        "cflags": ["-DXBOX_ONE_S"],
        "report1": cp.REPORT1_ONE_S,
        "pnp_pid": cp.PNP_PID_ONE_S,
        "report_len": 18,   # HIDP 0xa1 + report ID 0x01 + 16 data bytes
        "report2_ac_home": True,
        "extra_hooks": [
            # Distinct mode-3 BD_ADDR so switching between elite (0b05) and one-s (02fd)
            # never collides with cached Windows/macOS/Linux Bluetooth SDP/HID entries:
            # 0x0101f096: `adds r1, r1, #1` (0x1c49) -> `adds r1, r1, #7` (0x1dc9).
            (0x0101F096, bytes.fromhex("c91d"), "mode 3 BD_ADDR salt for one-s"),
        ],
    },
}
DEFAULT_XBOX = "one-s"


def compile_cave(work: Path, extra_cflags: list[str] | None = None) -> tuple[bytes, dict[str, int]]:
    objs = []
    for src in ("elite.c", "hooks.S"):
        o = work / (src + ".o")
        flags = CC + (extra_cflags or [] if src.endswith(".c") else [])
        subprocess.run(flags + ["-c", str(SRC / src), "-o", str(o)], check=True)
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


def build_profile(raw: bytes, stock_app: bytes, profile_name: str) -> dict:
    prof = PROFILES[profile_name]
    app = bytearray(stock_app)

    with tempfile.TemporaryDirectory() as td:
        cave, syms = compile_cave(Path(td), prof["cflags"])
    print(f"[{profile_name}] cave: {len(cave)} bytes at {cp.CAVE:#010x}")
    for s in ("elite_bt_mode", "elite_boot_select", "elite_tick_select",
              "elite_keep_reboot", "elite_get_bdaddr", "elite_write_pairing_slot",
              "elite_reconnect_slot", "elite_read_wakeup_slot",
              "elite_read_sw2_wake", "elite_check_sw2_wake",
              "elite_clear_sw2_wake", "elite_save_sw2_wake",
              "elite_build", "elite_name"):
        print(f"  {s} = {syms[s]:#010x}")

    rlen = prof["report_len"]
    # Input stock app is already SHA-256 pinned by validate_stock_dat(), so no
    # stock instruction preimages need to be embedded here or in the JSON patch.
    hook_specs = [
        (0x0101F250, thumb_bl(0x0101F250, syms["elite_bt_mode"]),
         "selector: BT -> mode 0/3"),
        (0x0102A5CC, thumb_bl(0x0102A5CC, syms["elite_boot_select"]),
         "boot: restore 4-slot BT state + select"),
        (0x01023CB8, thumb_bl(0x01023CB8, syms["elite_tick_select"]),
         "main loop: power-on 4-slot chord window"),
        (0x01028BBC, thumb_bl(0x01028BBC, syms["elite_keep_reboot"]),
         "reconnect retry: keep active BT slot across reboot"),
        (0x0101C432, thumb_bl(0x0101C432, syms["elite_keep_reboot"]),
         "pair button: keep active BT slot across reboot"),
        (0x0101F04E, thumb_bl(0x0101F04E, syms["elite_get_bdaddr"]),
         "BT init BD_ADDR: per-slot salt"),
        (0x0101D41E, thumb_bl(0x0101D41E, syms["elite_get_bdaddr"]),
         "WakeUpNS BD_ADDR: per-slot salt"),
        (0x0102AFE0, thumb_bl(0x0102AFE0, syms["elite_get_bdaddr"]),
         "Switch Device Info BD_ADDR: per-slot salt"),
        (0x0101A594, thumb_bl(0x0101A594, syms["elite_write_pairing_slot"]),
         "BT pairing save: write to active flash slot"),
        (0x01028A18, thumb_bl(0x01028A18, syms["elite_reconnect_slot"]),
         "BT reconnect: index active flash slot"),
        (0x0102BE62, thumb_bl(0x0102BE62, syms["elite_read_wakeup_slot"]),
         "WakeUpNS: copy active flash slot record"),
        (0x0101DA22, thumb_bl(0x0101DA22, syms["elite_read_sw2_wake"]),
         "Switch 2 BLE wake read: gate to flash slot 0 (Right)"),
        (0x0102913A, thumb_bl(0x0102913A, syms["elite_check_sw2_wake"]),
         "Switch 2 wake host-change check: gate to flash slot 0"),
        (0x0101C42C, thumb_bl(0x0101C42C, syms["elite_clear_sw2_wake"]),
         "Switch 2 wake Pair clear: gate to flash slot 0"),
        (0x01024942, thumb_bl(0x01024942, syms["elite_save_sw2_wake"]),
         "Switch 2 wake save: gate to flash slot 0"),
        (0x01023B80, bytes.fromhex("0328"),
         "pair button: enable in mode 3 (replaces unused mode 1)"),
        (0x01027074, thumb_bl(0x01027074, syms["elite_build"]),
         "mode 3 input builder"),
        (0x010270BC, bytes((rlen, 0x22)),
         f"mode 3 report length 17 -> {rlen}"),
        (0x01028CB6, thumb_bl(0x01028CB6, syms["elite_name"]),
         "mode 3 Bluetooth name"),
        (0x01028CE4, bytes.fromhex("26e0"),
         "mode 3: keep stock LMP/Sniff features (skip BT_ResetFeatures + BT_SetSniff(0,0))"),
        *prof.get("extra_hooks", []),
    ]

    for addr, new, what in hook_specs:
        cp.apply_patch_bytes(app, addr, new, what, expected_len=len(new))

    o = cp.SDP_ADDR - cp.BASE
    sdp = cp.build_sdp(
        bytes(stock_app[o:o + cp.SDP_LEN]),
        prof["report1"],
        pnp_pid=prof["pnp_pid"],
        report2_ac_home=prof["report2_ac_home"],
    )
    delta = len(sdp) - cp.SDP_LEN
    cave_padded = cave + b"\xff" * (-len(cave) % 4)
    sdp_addr = cp.CAVE + len(cave_padded)
    cave_full = cave_padded + sdp
    print(f"  SDP blob: {len(sdp):#x} bytes at {sdp_addr:#010x} (stock {cp.SDP_LEN:#x}, "
          f"PnP PID {prof['pnp_pid'].hex()})")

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
    app_sha = cp.sha256(patched_app)
    print(f"  app {len(patched_app):#x} bytes, sha256 {app_sha}")

    choice_doc = {
        "pnp_pid": prof["pnp_pid"].hex(),
        "patched_app_len": len(patched_app),
        "patched_app_sha256": app_sha,
        "cave_hex": cave.hex(),
        "report1_hex": prof["report1"].hex(),
        **({"report2_ac_home": True} if prof["report2_ac_home"] else {}),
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
    return {
        "choice_doc": choice_doc,
        "patched_app": patched_app,
        "out_dat": out_dat,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    src_g = ap.add_mutually_exclusive_group(required=True)
    src_g.add_argument("--fetch", action="store_true",
                       help="fetch stock public v2.01 from 8BitDo API (cached under backups/)")
    src_g.add_argument("--base", type=Path, help="local stock type 97 v2.01 .dat")
    ap.add_argument("--xbox", choices=tuple(PROFILES), default=DEFAULT_XBOX,
                    help=f"Xbox Bluetooth Classic profile for -o/--app-out (default: {DEFAULT_XBOX})")
    ap.add_argument("--export-patch", type=Path,
                    help="write redistribution-safe JSON patch with all --xbox profiles "
                         "(e.g. dist/u2bt-controller-v2.01-elite.patch.json)")
    ap.add_argument("-o", "--output", type=Path, help="write repacked section-1 .dat")
    ap.add_argument("--app-out", type=Path, help="also write patched plaintext app")
    a = ap.parse_args()

    raw = cp.fetch_public_201(cache_path=DEFAULT_CACHE) if a.fetch else cp.load_stock_dat(a.base)
    stock_app = cp.validate_stock_dat(raw)

    if a.export_patch:
        built = {name: build_profile(raw, stock_app, name) for name in PROFILES}
        def_doc = built[DEFAULT_XBOX]["choice_doc"]
        doc = {
            "format": cp.PATCH_FORMAT,
            "target": "8BitDo Ultimate 2 Bluetooth Controller (type 97, YC3121-L, v2.01)",
            "base_dat_sha256": cp.STOCK_DAT_SHA256,
            "base_app_sha256": cp.STOCK_APP_SHA256,
            "cave_addr": cp.CAVE,
            **def_doc,
            "options": {
                "xbox": {
                    "default": DEFAULT_XBOX,
                    "choices": {name: built[name]["choice_doc"] for name in PROFILES},
                }
            },
        }
        cp.atomic_write_bytes(a.export_patch, (json.dumps(doc, indent=2) + "\n").encode("utf-8"))
        # Self-check: applying every profile (and the default) must reproduce out_dat identically.
        for name in PROFILES:
            rt_dat, rt_app = cp.apply_patch_file(raw, a.export_patch, {"xbox": name})
            if rt_app != built[name]["patched_app"] or rt_dat != built[name]["out_dat"]:
                sys.exit(f"SELF-TEST FAILED: JSON patch round-trip mismatch for xbox={name}")
        rt_dat, rt_app = cp.apply_patch_file(raw, a.export_patch)
        if rt_app != built[DEFAULT_XBOX]["patched_app"] or rt_dat != built[DEFAULT_XBOX]["out_dat"]:
            sys.exit("SELF-TEST FAILED: JSON patch default round-trip mismatch")
        print(f"wrote {a.export_patch} (round-trip verified for {', '.join(PROFILES)}; "
              f"default xbox={DEFAULT_XBOX})")
        chosen = built[a.xbox]
    else:
        chosen = build_profile(raw, stock_app, a.xbox)

    if a.output:
        cp.atomic_write_bytes(a.output, chosen["out_dat"])
        print(f"wrote {a.output} ({len(chosen['out_dat'])} bytes)")
    if a.app_out:
        cp.atomic_write_bytes(a.app_out, chosen["patched_app"])
        print(f"wrote {a.app_out} ({len(chosen['patched_app'])} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
