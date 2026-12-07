#!/usr/bin/env python3
"""Patch and flash an 8BitDo Ultimate 2 Wireless (v1.10, PID 0x6012) in USB boot mode.

Default workflow (no toolchain or external .dat needed if your controller is on stock v1.10):
  1. Dry-run (read-only):   python3 tools/flash.py
  2. Flash + auto-backup:   python3 tools/flash.py --execute

Re-flashing a controller that already has this patch (or restoring stock v1.10):
  - Upgrade using your saved backup:
      python3 tools/flash.py --base backups/u2w-stock-v1.10.image.bin --execute
  - Restore exact stock v1.10:
      python3 tools/flash.py --restore backups/u2w-stock-v1.10.image.bin --execute
"""

from __future__ import annotations

import argparse
import sys
import time
from pathlib import Path

from u2w_boot import (
    APP_END,
    APP_START,
    BOOTLOADER_SHA256,
    ERASE_END,
    ERASED_SECTOR,
    IMAGE_SIZE,
    LOGICAL_PID,
    METADATA_LEN,
    METADATA_START,
    SECTOR_SIZE,
    STOCK_IMAGE_SHA256,
    TAIL_SIZE,
    WRITE_CHUNK,
    BootPad,
    apply_patch_file,
    patch_options,
    atomic_write_bytes,
    expected_sector_bytes,
    find_boot_device,
    load_stock_image,
    sha256,
    validate_and_fix_image,
    validate_update_metadata,
)

ROOT = Path(__file__).resolve().parents[1]
DIST_PATCHES = {
    "switch2": ROOT / "dist" / "u2w-v1.10-switch2.patch.json",
    "switch1": ROOT / "dist" / "u2w-v1.10-switch1.patch.json",
}
DEFAULT_VARIANT = "switch2"
DEFAULT_PATCH = DIST_PATCHES[DEFAULT_VARIANT]
DEFAULT_BACKUP = ROOT / "backups" / "u2w-stock-v1.10.image.bin"


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    ap.add_argument(
        "--variant",
        choices=tuple(DIST_PATCHES),
        help="Switch mode variant: switch2 = Switch 2 Pro Controller BLE & wired (default), "
        "switch1 = Switch 1 Pro Controller BLE HOGP & wired",
    )
    ap.add_argument(
        "--patch",
        type=Path,
        help=f"path to a custom u2w-telink-patch-v1 JSON file (overrides --variant; default: {DEFAULT_PATCH.relative_to(ROOT)})",
    )
    ap.add_argument(
        "--base",
        type=Path,
        help="path to stock U2W v1.10 .dat or raw 0x23800 app backup (optional if controller is currently on stock v1.10)",
    )
    ap.add_argument(
        "--image",
        type=Path,
        help="flash a pre-built 0x23800 image directly (requires --base for invariant verification)",
    )
    ap.add_argument(
        "--tail",
        type=Path,
        help="with --image: optional .tail.bin (.cave_ext) written to the erased tail "
        f"[{APP_END:#07x}, {ERASE_END:#07x}) in the last app sector",
    )
    ap.add_argument(
        "--restore",
        type=Path,
        help="restore exact stock v1.10 from a saved backup .bin or stock .dat",
    )
    ap.add_argument(
        "--backup-out",
        type=Path,
        default=DEFAULT_BACKUP,
        help=f"where to save stock v1.10 app backup before flashing (default: {DEFAULT_BACKUP.relative_to(ROOT)})",
    )
    ap.add_argument(
        "--xbox",
        choices=("series", "elite", "elite-legacy"),
        help="Xbox BLE mode identity: series = Xbox Series X|S (default, broadest compatibility; "
        "Windows XInput, Square = Share), elite = Xbox Elite Series 2 0b22 (Windows XInput, "
        "separate paddles in Windows/Linux Steam), elite-legacy = Xbox Elite Series 2 0b05 "
        "(separate paddles on macOS/iOS/tvOS and Linux Steam with tools/udev rule)",
    )
    ap.add_argument("--path", help="select a specific hidraw path")
    ap.add_argument(
        "--recover-unknown",
        action="store_true",
        help="allow --base/--restore even if the currently installed app image is unrecognized/corrupt",
    )
    ap.add_argument(
        "--execute",
        action="store_true",
        help="actually send erase/write commands (default is read-only dry-run)",
    )
    args = ap.parse_args()

    if args.restore and args.image:
        sys.exit("cannot combine --restore and --image")
    if args.variant and args.patch:
        sys.exit("cannot combine --variant and --patch")
    if (args.restore or args.image) and (args.variant or args.patch or args.xbox):
        sys.exit("cannot combine --restore/--image with --variant, --patch, or --xbox")
    if args.image and not args.base:
        sys.exit("--image requires --base (stock v1.10 .dat or backup .bin) for safety checks")
    if args.recover_unknown and not (args.base or args.restore):
        sys.exit("--recover-unknown requires --base or --restore")
    if args.tail and not args.image:
        sys.exit("--tail requires --image")
    image_tail = b""
    if args.image and not args.tail:
        sibling = args.image.with_name(args.image.name.replace(".image.bin", ".tail.bin"))
        if sibling != args.image and sibling.exists():
            sys.exit(f"{args.image} has companion {sibling}: pass --tail {sibling}")
    if args.tail:
        image_tail = args.tail.read_bytes()
        if not 1 <= len(image_tail) <= TAIL_SIZE:
            sys.exit(f"--tail size {len(image_tail)} outside 1..{TAIL_SIZE}")

    variant = args.variant or DEFAULT_VARIANT
    patch_path = args.patch if args.patch is not None else DIST_PATCHES[variant]

    stock: bytes | None = None
    if args.restore:
        stock = load_stock_image(args.restore)
    elif args.base:
        stock = load_stock_image(args.base)

    dev_info = find_boot_device(args.path)
    print(f"opening 2dc8:3208 at {dev_info['path']}", file=sys.stderr)
    pad = BootPad(dev_info)
    try:
        fw_pid = pad.identify()
        print(f"identify: logical PID {fw_pid:#06x}")
        if fw_pid != LOGICAL_PID:
            sys.exit(
                f"ABORT: logical PID {fw_pid:#06x} != {LOGICAL_PID:#06x} "
                "(this firmware is ONLY for 8BitDo Ultimate 2 Wireless)"
            )

        boot_region = pad.read_range(0, APP_START, label="preflight bootloader")
        boot_sha = sha256(boot_region)
        if boot_sha != BOOTLOADER_SHA256:
            sys.exit(
                f"ABORT: bootloader [0x0000, 0x5000) SHA-256 {boot_sha} "
                f"!= verified U2W v1.10 bootloader {BOOTLOADER_SHA256}"
            )

        meta_region = pad.read_range(
            METADATA_START, METADATA_LEN, label="preflight metadata"
        )
        try:
            validate_update_metadata(meta_region)
        except ValueError as exc:
            sys.exit(f"ABORT: {exc}")

        app_and_tail = pad.read_range(
            APP_START, ERASE_END - APP_START, label="preflight app+tail"
        )
        cur_app = app_and_tail[:IMAGE_SIZE]
        cur_tail = app_and_tail[IMAGE_SIZE:]
        cur_sha = sha256(cur_app)
        if cur_tail != ERASED_SECTOR[: len(cur_tail)]:
            # Stock v1.10 leaves the tail erased; only a previous .cave_ext custom flash fills it.
            if cur_sha == STOCK_IMAGE_SHA256:
                sys.exit(f"ABORT: non-erased bytes in tail [{APP_END:#07x}, {ERASE_END:#07x})")
            print(f"device tail [{APP_END:#07x}, {ERASE_END:#07x}) holds .cave_ext data from an earlier custom flash")

        print(f"device app SHA-256: {cur_sha}")

        if stock is None:
            if cur_sha != STOCK_IMAGE_SHA256:
                sys.exit(
                    "ABORT: controller is not running stock U2W v1.10 "
                    f"(expected {STOCK_IMAGE_SHA256}).\n"
                    "  - If on an older/newer stock version, update to stock v1.10 first.\n"
                    "  - If already running a custom build, pass --base <backup-or-v1.10.dat>."
                )
            stock = cur_app
            if args.backup_out.exists():
                try:
                    load_stock_image(args.backup_out)
                except ValueError as exc:
                    sys.exit(
                        f"ABORT: existing backup {args.backup_out} failed verification ({exc}).\n"
                        "  Remove or move the corrupt file, or pass a different --backup-out path."
                    )
                print(f"verified existing stock v1.10 backup at {args.backup_out}")
            else:
                atomic_write_bytes(args.backup_out, stock, mode=0o600)
                print(f"saved stock v1.10 backup to {args.backup_out}")
        elif cur_sha != STOCK_IMAGE_SHA256:
            try:
                validate_and_fix_image(bytearray(cur_app), stock, fix_sums=False)
            except ValueError as exc:
                if not args.recover_unknown:
                    sys.exit(
                        f"ABORT: installed app image is not stock v1.10 or a valid v1.10 Telink patch ({exc}).\n"
                        "  - If on a different stock version, update to stock v1.10 first.\n"
                        "  - If recovering from an interrupted flash, re-run with --recover-unknown."
                    )
                print(f"WARNING: --recover-unknown set; overwriting unrecognized app ({exc})")

        tail = b""
        if args.restore:
            target = stock
            print("mode: RESTORE exact stock U2W v1.10")
        elif args.image:
            target = validate_and_fix_image(
                bytearray(args.image.read_bytes()), stock, fix_sums=False
            )
            tail = image_tail
            print(f"mode: FLASH custom image {args.image}")
        else:
            opts = {"xbox": args.xbox} if args.xbox else None
            target, tail = apply_patch_file(stock, patch_path, opts)
            print(f"mode: PATCH & FLASH using {patch_path}")
            if args.patch is None:
                print(
                    f"option --variant: {variant} "
                    f"(choices: {', '.join(DIST_PATCHES)}; default {DEFAULT_VARIANT})"
                )
            for name, (default, choices) in patch_options(patch_path).items():
                chosen = (opts or {}).get(name, default)
                print(f"option --{name}: {chosen} (choices: {', '.join(choices)}; default {default})")

        print(f"target app SHA-256: {sha256(target)}")
        if tail:
            print(f"target tail SHA-256: {sha256(tail)} ({len(tail)} bytes at {APP_END:#07x})")
        flash_data = target + tail

        # Plan changed sectors, leaving header sector 0x5000 until last.
        order = [*range(APP_START + SECTOR_SIZE, ERASE_END, SECTOR_SIZE), APP_START]
        planned: list[int] = []
        for addr in order:
            off = addr - APP_START
            cur = app_and_tail[off : off + SECTOR_SIZE]
            exp = expected_sector_bytes(target, addr, tail)
            if cur != exp:
                planned.append(addr)

        print(f"pre-flight checks passed; sectors to update ({len(planned)}): {[hex(a) for a in planned]}")
        if not planned:
            print("Device already matches target image. Nothing to do.")
            return 0

        if not args.execute:
            print("DRY RUN ONLY — pass --execute to erase and program these sectors.")
            return 0

        t0 = time.monotonic()
        for idx, addr in enumerate(planned, 1):
            exp = expected_sector_bytes(target, addr, tail)
            prog_len = min(SECTOR_SIZE, len(flash_data) - (addr - APP_START))
            print(
                f"[{idx:2d}/{len(planned)}] sector {addr:#07x}: erasing...",
                end="",
                flush=True,
            )
            pad.erase_sector(addr)

            print(" programming...", end="", flush=True)
            off = addr - APP_START
            for chunk_off in range(0, prog_len, WRITE_CHUNK):
                chunk = flash_data[off + chunk_off : off + min(chunk_off + WRITE_CHUNK, prog_len)]
                pad.write_chunk(addr + chunk_off, chunk)

            print(" verifying...", end="", flush=True)
            got = pad.read_range(addr, SECTOR_SIZE)
            if got != exp:
                print(" MISMATCH!")
                sys.exit(f"ABORT: readback mismatch on sector {addr:#07x}")
            print(" OK")

        post_app_tail = pad.read_range(
            APP_START, ERASE_END - APP_START, label="post-verify app+tail"
        )
        if post_app_tail[:IMAGE_SIZE] != target:
            sys.exit("ABORT: final app readback does not match target image!")
        if post_app_tail[IMAGE_SIZE:] != (tail + ERASED_SECTOR)[:TAIL_SIZE]:
            sys.exit("ABORT: final tail readback does not match expected .cave_ext / 0xff tail!")

        elapsed = time.monotonic() - t0
        print(f"\nSUCCESS: {len(planned)} sector(s) flashed and verified in {elapsed:.1f}s.")
        print(f"Verified app SHA-256: {sha256(post_app_tail[:IMAGE_SIZE])}")
        print("Unplug USB and power-cycle the controller normally.")
        return 0
    finally:
        pad.close()


if __name__ == "__main__":
    raise SystemExit(main())
