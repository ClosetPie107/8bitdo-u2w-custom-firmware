#!/usr/bin/env python3
"""Build U2W v1.10 Switch 2 BLE custom firmware from TC32 C/ASM sources."""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
BUILD = PATCHES / "build"

sys.path.insert(0, str(ROOT / "tools"))
from u2w_boot import (  # noqa: E402
    APP_START,
    PATCH_SECTIONS,
    load_stock_image,
    sha256,
    validate_and_fix_image,
)

RELOCATED_SECTIONS = {".hook_profile_leds": 0x07D4, ".elite_stack_top": 0x00D4}

STOCK_HOOK_BYTES = {
    ".elite_stack_top": "00 80 84 00",
    ".hook_usb_init": "03 90 89 9c",
    ".hook_usb_poll": "03 90 8a 9c",
    ".hook_usb_vbus": "03 90 27 9a",
    ".hook_elite_notify": "0a 90 36 9a",
    ".hook_usb_out": "fd 97 c7 99",
    ".hook_usb_cfg_desc": "fd 97 92 9a",
    ".hook_usb_dev_desc": "fd 97 d6 9a",
    ".hook_usb_str_mfr": "fd 97 06 9b",
    ".hook_usb_str_product": "fd 97 06 9b",
    ".hook_usb_hid_desc": "fd 97 61 9a",
    ".hook_usb_report_desc": "fd 97 6b 9a",
    ".hook_usb_setup": "ff 97 38 9f",
    ".hook_usb_setup_data": "ff 97 1b 9f",
    ".hook_usb_ep6_rx": "fd 97 57 98",
    ".hook_usb_ep6_vendor": "fe 97 3e 9a",
    ".hook_batt_refresh": "ff 97 a8 9e",  # tjl 0xdf24 at 0xe1d0
    ".hook_adv_enable": "08 90 99 98",  # tjl 0x15768 at 0xd632
    ".elite_name_ptr": "68 b4 01 00",
    ".elite_pnp_ptr": "4c b5 01 00",
    ".elite_rumble_ptr": "35 d5 00 00",
    ".elite_map_ptr": "d8 b4 01 00",
    ".elite_map_len": "71 00 00 00",
}

STOCK_SYMS = {
    "stock_copy_bytes": 0x135F0,
    "stock_compare_bytes": 0x13578,
    "stock_fill_bytes": 0x135DC,
    "stock_ll_init_slave": 0x161BC,
    "stock_matrix_set_all_columns": 0x0ED74,
    "stock_matrix_set_column": 0x0ECD0,
    "stock_matrix_read_rows": 0x0ED8C,
    "stock_delay_us": 0x01B1C,
    "stock_att_set_table": 0x17908,
    "stock_smp_init": 0x19FC8,
    "stock_ll_reg_ltk_cb": 0x16240,
    "stock_ll_set_adv_data": 0x158B4,
    "stock_ll_set_scan_rsp": 0x15938,
    "stock_ll_set_adv_enable": 0x15768,
    "stock_gatt_exchange_mtu": 0x187F0,
    "stock_gatt_notify": 0x188D0,
    "stock_ll_ltk_reply": 0x1729C,
    "stock_ll_ltk_neg_reply": 0x172D8,
    "stock_disconn_check": 0x10E94,
    "stock_gatt_init": 0x0D75C,
    "stock_bond_count": 0x1A018,
    "stock_conn_param_update": 0x18CAC,
    "stock_batt_notify": 0x0E1CC,
    "stock_battery_level": 0x00845A04,  # Stock ATT handle 0x002C value
    "stock_start_pairing": 0x0FC0C,
    "stock_noop": 0x0FCE0,
    "stock_input_report": 0x0E248,
    "stock_ble_app_loop": 0x0D6A0,
    "stock_24g_init": 0x0FF94,
    "stock_profile_led_slot": 0x0DA74,
    "stock_is_non_ble": 0x0EEF8,
    "stock_set_rumble": 0x12220,
    "stock_ble_rumble": 0x0D534,
    "stock_hid_name": 0x1B468,
    "stock_hid_map": 0x1B4D8,
    "stock_hid_pnp": 0x1B54C,
    "stock_get_imu": 0x0E1F0,
    "stock_get_battery_pct": 0x0DF24,
    "stock_flash_erase_sector": 0x12774,
    "stock_flash_enable_writes": 0x0E690,
    "stock_flash_protect": 0x0E610,
    "stock_l2cap_rx": 0x18F74,
    "stock_ll_tx_fifo_num": 0x02FF8,
    "stock_usb_init": 0x11260,
    "stock_analog_read": 0x018C0,
    "stock_analog_write": 0x01900,
    "stock_usb_poll": 0x112C0,
    "stock_usb_vbus_poll": 0x10E14,
    "stock_usb_out": 0x10EA0,
    "stock_usb_ep4_send": 0x10EF8,
    "stock_uart_request": 0x1045C,
    "stock_usb_ctrl_send": 0x13640,
    "stock_usb_setup": 0x1386C,
    "stock_usb_ep6_rx": 0x10C04,
    "stock_usb_ep6_vendor": 0x11FD8,
    "stock_usb_cfg_desc": 0x10C28,
    "stock_usb_hid_desc": 0x10C4C,
    "stock_usb_report_desc": 0x10C70,
    "stock_usb_dev_desc": 0x10CC4,
    "stock_usb_str_mfr": 0x10D3C,
    "stock_usb_str_product": 0x10D48,
    "stock_aes_ll_encrypt": 0x1B058,
}


def find_tc32_bin() -> Path:
    env = os.environ.get("TC32_BIN")
    if env:
        p = Path(env)
        if (p / "tc32-elf-gcc").is_file():
            return p
    which = shutil.which("tc32-elf-gcc")
    if which:
        return Path(which).resolve().parent
    default = Path.home() / ".local" / "opt" / "tc32" / "bin"
    if (default / "tc32-elf-gcc").is_file():
        return default
    sys.exit(
        "tc32-elf-gcc not found. Install the TC32 toolchain and put it on PATH "
        "or set TC32_BIN=/path/to/tc32/bin."
    )


def run(cmd: list[str]) -> str:
    res = subprocess.run(cmd, text=True, capture_output=True)
    if res.returncode != 0:
        sys.stderr.write(res.stderr)
        res.check_returncode()
    return res.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base",
        type=Path,
        required=True,
        help="path to stock U2W v1.10 .dat or raw 0x23800 app backup",
    )
    parser.add_argument(
        "--variant",
        choices=("switch2", "switch1"),
        default="switch2",
        help="BLE console mode variant to build (default: switch2; switch1 builds Switch 1 Pro BLE HOGP for macOS/PC/Linux)",
    )
    parser.add_argument("--bond-diagnostics", action="store_true")
    parser.add_argument("--xbox-series", action="store_true",
                        help="Xbox BLE mode as Xbox Series X|S (045e:0b13, 16-byte report) for Windows XInput")
    parser.add_argument("--xbox-modern", action="store_true",
                        help="Xbox BLE mode as Xbox Elite Series 2 with 5.13+ BLE firmware (045e:0b22, 19-byte report)")
    parser.add_argument("--usb-trace", action="store_true",
                        help="switch2: record wired Pro 2 USB setup/bulk activity in RAM (read via c0 7f)")
    parser.add_argument(
        "--export-patch",
        type=Path,
        help="write a redistribution-safe JSON patch (original TC32 bytes only)",
    )
    args = parser.parse_args()
    if args.variant == "switch1" and args.bond_diagnostics:
        parser.error("--bond-diagnostics is only supported with --variant switch2")
    build = (
        BUILD / "switch1"
        if args.variant == "switch1"
        else (BUILD / "bond-diagnostics" if args.bond_diagnostics else BUILD)
    )
    defines = ["-DSW1_MODE"] if args.variant == "switch1" else (["-DS2_BOND_DIAGNOSTICS"] if args.bond_diagnostics else [])
    if args.usb_trace:
        defines.append("-DS2_USB_TRACE")
    if args.xbox_modern:
        args.xbox_series = True
        defines.append("-DELITE_MODERN")
    if args.xbox_series:
        defines.append("-DELITE_SERIES")
    wired_dinput_secs = {
        ".hook_usb_init", ".hook_usb_poll", ".hook_usb_vbus", ".hook_usb_out", ".wired_dinput_desc",
    }
    wired_switch_secs = {
        ".hook_usb_cfg_desc", ".hook_usb_dev_desc", ".hook_usb_str_mfr",
        ".hook_usb_str_product", ".hook_usb_hid_desc", ".hook_usb_report_desc",
    }
    # Wired Pro Controller 2 (switch2 only): EP0 vendor requests and the EP6 bulk channel.
    wired_pro2_secs = {
        ".hook_usb_setup", ".hook_usb_setup_data", ".hook_usb_ep6_rx", ".hook_usb_ep6_vendor",
    }
    sections = (
        [s for s in PATCH_SECTIONS if s[0] not in wired_dinput_secs | wired_switch_secs | wired_pro2_secs]
        if args.bond_diagnostics
        else [s for s in PATCH_SECTIONS if s[0] != ".hook_profile_leds"]
    )
    if args.variant == "switch1":
        sections = [s for s in sections if s[0] not in wired_pro2_secs]
    else:  # Pro Controller 2 descriptors have no string indices: keep the stock string getters
        sections = [s for s in sections if s[0] not in {".hook_usb_str_mfr", ".hook_usb_str_product"}]
    if not args.xbox_series:  # only the Series map is longer than the stock ATT length
        sections = [s for s in sections if s[0] != ".elite_map_len"]
    if args.variant == "switch1":  # .cave_tail holds switch2 constants only
        sections = [s for s in sections if s[0] not in (".cave_tail", ".cave_ext")]
    tc32_bin = find_tc32_bin()

    build.mkdir(parents=True, exist_ok=True)
    gcc = str(tc32_bin / "tc32-elf-gcc")
    ld = str(tc32_bin / "tc32-elf-ld")
    objcopy = str(tc32_bin / "tc32-elf-objcopy")
    objdump = str(tc32_bin / "tc32-elf-objdump")
    readelf = str(tc32_bin / "tc32-elf-readelf")

    sources = (
        ("csa2.c", "sw1_gatt.c", "sw1_proto.c", "elite.c")
        if args.variant == "switch1"
        else ("csa2.c", "s2_gatt.c", "s2_proto.c", "elite.c")
    )
    objs: list[str] = []
    for src in sources:
        obj = build / (Path(src).stem + ".o")
        run([
            gcc, "-std=gnu99", "-Os", "-Wall", "-Werror", "-ffreestanding", "-fno-builtin",
            "-fno-jump-tables", "-ffunction-sections", "-fdata-sections", *defines,
            "-c", str(PATCHES / src), "-o", str(obj),
        ])
        objs.append(str(obj))

    hooks_o = build / "hooks.o"
    run([gcc, "-x", "assembler-with-cpp", *defines, "-c", str(PATCHES / "hooks.s"), "-o", str(hooks_o)])
    objs.append(str(hooks_o))

    elf = build / "patch.elf"
    ld_cmd = [ld, "-N", "-T", str(PATCHES / "link.ld"), "--no-check-sections"]
    # Wired RAM below the Elite block: switch2 S2_USB (32 B, +128 B trace) incl. the 8 B
    # wired-mode state at its tail; switch1 only needs that 8 B state.
    usb_reserve = 0 if args.bond_diagnostics else (
        (160 if args.usb_trace else 32) if args.variant == "switch2" else 8)
    ld_cmd += ["--defsym", f"wired_usb_ram_reserve={usb_reserve}"]
    # Series HID map RAM buffer (198 B, rounded) below the wired state; the stack starts below it.
    ld_cmd += ["--defsym", f"elite_hidmap_reserve={220 if args.xbox_modern else 200 if args.xbox_series else 0}"]
    for name, addr in STOCK_SYMS.items():
        ld_cmd += ["--defsym", f"{name}={addr:#x}"]
    ld_cmd += objs + ["-o", str(elf)]
    run(ld_cmd)

    sec_hdrs = run([readelf, "-SW", str(elf)])
    alloc_addrs = {}
    for line in sec_hdrs.splitlines():
        match = re.match(
            r"^\s*\[\s*\d+\]\s+(\.\S+)\s+\S+\s+([\da-f]+)\s+[\da-f]+\s+"
            r"([\da-f]+)\s+[\da-f]+\s+(\S+)",
            line,
        )
        if match:
            name, addr, size, flags = match.groups()
            if "A" in flags and int(size, 16):
                alloc_addrs[name] = int(addr, 16)
    if ".cave_ext" not in alloc_addrs:
        sections = [s for s in sections if s[0] != ".cave_ext"]
    expected_addrs = {name: RELOCATED_SECTIONS.get(name, addr) for name, addr, _ in sections}
    if alloc_addrs != expected_addrs:
        raise RuntimeError(f"ELF section addresses differ from image layout: {alloc_addrs}")

    (build / "patch.dis").write_text(run([objdump, "-d", str(elf)]))

    stock = load_stock_image(args.base)
    buf = bytearray(stock)
    patch_sections = []
    tail = b""

    for sec, flash_addr, max_len in sections:
        bin_path = build / f"{sec.lstrip('.')}.bin"
        run([objcopy, "-O", "binary", "-j", sec, str(elf), str(bin_path)])
        blob = bin_path.read_bytes()
        if not blob:
            raise RuntimeError(f"section {sec} is empty")
        if len(blob) > max_len:
            raise RuntimeError(f"section {sec} size {len(blob)} > max {max_len}")
        if sec == ".cave_ext":
            tail = blob
            patch_sections.append({
                "name": sec,
                "flash_addr": flash_addr,
                "data_hex": blob.hex(),
            })
            print(f"tail    {sec:20s} @ flash {flash_addr:#07x} ({len(blob):4d} bytes)")
            continue
        img_off = flash_addr - APP_START
        if sec in (".cave", ".cave_elite", ".cave_tail") and any(b != 0 for b in buf[img_off : img_off + len(blob)]):
            raise RuntimeError(f"cave at {flash_addr:#x} is not all zeros in stock!")
        if sec in STOCK_HOOK_BYTES:
            expected = bytes.fromhex(STOCK_HOOK_BYTES[sec])
            if len(blob) != len(expected) or buf[img_off : img_off + len(expected)] != expected:
                raise RuntimeError(f"stock bytes differ at {sec} ({flash_addr:#x})")
        buf[img_off : img_off + len(blob)] = blob
        patch_sections.append({
            "name": sec,
            "flash_addr": flash_addr,
            "data_hex": blob.hex(),
        })
        print(f"patched {sec:20s} @ flash {flash_addr:#07x} ({len(blob):4d} bytes)")

    patched = validate_and_fix_image(buf, stock, fix_sums=True)
    out_path = build / f"u2w-1.10-{args.variant}-ble.image.bin"
    out_path.write_bytes(patched)
    tail_path = out_path.with_name(out_path.name.replace(".image.bin", ".tail.bin"))
    tail_path.unlink(missing_ok=True)
    if tail:
        tail_path.write_bytes(tail)

    if args.export_patch:
        args.export_patch.parent.mkdir(parents=True, exist_ok=True)
        patch_doc = {
            "format": "u2w-telink-patch-v1",
            "target_model": "8BitDo Ultimate 2 Wireless (PID 0x6012)",
            "base_version": "1.10",
            "base_image_sha256": sha256(stock),
            "patched_image_sha256": sha256(patched),
            **({"patched_tail_sha256": sha256(tail)} if tail else {}),
            "sections": patch_sections,
        }
        args.export_patch.write_text(json.dumps(patch_doc, indent=2) + "\n")
        print(f"wrote patch {args.export_patch}")

    print(f"wrote {out_path} (SHA-256 {sha256(patched)})")
    if tail:
        print(f"wrote {tail_path} (SHA-256 {sha256(tail)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
