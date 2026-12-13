#!/usr/bin/env python3
"""Flash the Ultimate 2 Bluetooth controller (type 97, YC3121-L) in USB boot mode.

Mirrors 8BitDo's official WebHID boot-mode updater for logical PID 0x600f:

  1. erase      class 05 cmd 0x0004, offset 0x01018000, total_len = section length
  2. write      class 05 cmd 0x0003, encrypted section bytes in 46-byte chunks
  3. save info  class 05 cmd 0x00c4, payload <u32 length><u32 version>
  4. reset      class 05 cmd 0x0007 (unless --no-reset)

Only section 1 (the Cortex-M0 application) is ever written; section 0 is never touched.

Safety:
  * opens only 2dc8:3208 and requires CMD_IDENTIFY == 0x600f;
  * validates stock v2.01 SHA-256 and repacked section-1 image before opening USB;
  * reads metadata (0x01017000) and persistent pairing records [0x0107c000, 0x01080000)
    before erasing, saves a local owner-only backup on first run, and verifies
    persistent records are byte-identical after flashing;
  * reads back the full application region and compares plaintext before save-info;
  * dry-run by default; pass --execute to erase and write.

Usage:
    # Dry run (fetches stock v2.01 from 8BitDo, applies dist patch in memory):
    python3 tools/u2bt_ctrl_flash.py --fetch

    # Flash Elite Series 2 Bluetooth patch + reset:
    python3 tools/u2bt_ctrl_flash.py --fetch --execute

    # Restore exact stock v2.01:
    python3 tools/u2bt_ctrl_flash.py --fetch --restore --execute
"""

from __future__ import annotations

import argparse
import hashlib
import struct
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
import u2bt_ctrl_patch as cp  # noqa: E402
import u2bt_ctrl_repack as rp  # noqa: E402

try:
    import hid
except ImportError:
    sys.exit("python hidapi is required: pip install hidapi")

VID = 0x2DC8
BOOT_PID = 0x3208
LOGICAL_PID = 0x600F

CLASS = 0x05
CMD_WRITE = 0x0003
CMD_ERASE = 0x0004
CMD_READ = 0x0005
CMD_RESET = 0x0007
CMD_IDENTIFY = 0x0008
CMD_SAVE = 0x00C4

REPORT_SIZE = 64
HEADER = 18
CHUNK = 46

APP_START = rp.APP_ADDR                 # 0x01018000
META_START, META_LEN = 0x01017000, 0x1000
PERSIST_START, PERSIST_END = 0x0107C000, 0x01080000
EXPECTED_VERSION = 201                  # stock v2.01

DEFAULT_PATCH = ROOT / "dist" / "u2bt-controller-v2.01-elite.patch.json"
DEFAULT_STOCK_CACHE = ROOT / "backups" / "u2bt-controller-stock-v2.01.dat"
BACKUPS_DIR = ROOT / "backups"


def crc16_modbus(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def packet(cmd: int, *, addr: int = 0, length: int = 0, total: int = 0,
           payload: bytes = b"") -> bytes:
    if len(payload) > CHUNK:
        raise ValueError("payload too long")
    pkt = bytearray(REPORT_SIZE + 1)          # leading 0: unnumbered report
    f = memoryview(pkt)[1:]
    f[0] = CLASS
    f[1:3] = cmd.to_bytes(2, "little")
    f[5:7] = length.to_bytes(2, "little")
    f[7:9] = (crc16_modbus(payload) if payload else 0).to_bytes(2, "little")
    f[9:13] = total.to_bytes(4, "little")
    f[13:17] = addr.to_bytes(4, "little")
    f[17:17 + len(payload)] = payload
    return bytes(pkt)


class BootPad:
    def __init__(self, info: dict):
        if hasattr(hid, "device"):
            self.dev = hid.device()
            self.dev.open_path(info["path"])
        else:
            self.dev = hid.Device(path=info["path"])

    def close(self):
        try:
            self.dev.close()
        except Exception:
            pass

    def _flush(self, max_packets: int = 64):
        """Drain queued HID input reports without blocking on cython-hidapi or ctypes hid."""
        if hasattr(self.dev, "set_nonblocking"):
            self.dev.set_nonblocking(1)
            try:
                for _ in range(max_packets):
                    if not self.dev.read(REPORT_SIZE):
                        break
            finally:
                self.dev.set_nonblocking(0)
        else:
            for _ in range(max_packets):
                if not self.dev.read(REPORT_SIZE, 1):
                    break

    def command(self, cmd, *, addr=0, length=0, total=0, payload=b"",
                timeout=2.0, retries=3, reply_len=0) -> bytes:
        pkt = packet(cmd, addr=addr, length=length, total=total, payload=payload)
        last = "timeout"
        for _ in range(retries):
            self._flush()
            if self.dev.write(pkt) != len(pkt):
                last = "short write"
                continue
            deadline = time.monotonic() + timeout
            while time.monotonic() < deadline:
                r = bytes(self.dev.read(REPORT_SIZE, 50))
                if not r:
                    continue
                if r[:2] != bytes((0, CLASS)):
                    last = f"bad prefix {r[:4].hex(' ')}"
                    continue
                status, echo = struct.unpack_from("<HH", r, 2)
                if echo != cmd:
                    last = f"echo {echo:#06x}"
                    continue
                if status != 0:
                    raise RuntimeError(f"cmd {cmd:#06x} @ {addr:#010x}: status {status:#06x}")
                if cmd == CMD_READ:
                    got_len = struct.unpack_from("<H", r, 6)[0]
                    got_addr = struct.unpack_from("<I", r, 14)[0]
                    if (got_addr, got_len) != (addr, length):
                        last = f"read echo {got_addr:#010x}+{got_len}"
                        continue
                return r[HEADER:HEADER + reply_len]
            time.sleep(0.05)
        raise RuntimeError(f"cmd {cmd:#06x} @ {addr:#010x} failed: {last}")

    def identify(self) -> int:
        return struct.unpack("<H", self.command(CMD_IDENTIFY, length=4, total=4,
                                                reply_len=2))[0]

    def read(self, start: int, length: int, label: str = "") -> bytes:
        out = bytearray()
        while len(out) < length:
            n = min(32, length - len(out))
            a = start + len(out)
            out += self.command(CMD_READ, addr=a, length=n, total=n, reply_len=n)
            if label and (len(out) % 0x2000 == 0 or len(out) == length):
                print(f"\r  {label}: {len(out):#x}/{length:#x}", end="", flush=True)
        if label:
            print()
        return bytes(out)


def find_device() -> dict:
    devs = [d for d in hid.enumerate(VID) if d["product_id"] == BOOT_PID]
    if len(devs) != 1:
        sys.exit(
            f"expected exactly one 2dc8:3208 boot device, found {len(devs)}. "
            "Power off the controller, then hold LB + RB while plugging in USB."
        )
    return devs[0]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    src_g = ap.add_mutually_exclusive_group(required=True)
    src_g.add_argument("--fetch", action="store_true",
                       help="fetch stock public v2.01 from 8BitDo API (cached under backups/)")
    src_g.add_argument("--base", type=Path, help="local stock type 97 v2.01 .dat")
    src_g.add_argument("--package", type=Path, help="prebuilt section-1 type 97 .dat")
    ap.add_argument("--patch", type=Path, default=DEFAULT_PATCH,
                    help="JSON patch file (default: dist/u2bt-controller-v2.01-elite.patch.json)")
    ap.add_argument(
        "--xbox",
        choices=("one-s", "elite"),
        help="Xbox Bluetooth Classic identity: one-s = Xbox One S 045e:02fd "
        "(standard 16-byte report, broadest compatibility including Windows XInput & iPadOS; default), "
        "elite = Xbox Elite Series 2 045e:0b05 (39-byte report with 4 independent paddles)",
    )
    ap.add_argument("--restore", action="store_true",
                    help="flash exact stock v2.01 section 1 instead of applying --patch")
    ap.add_argument("--execute", action="store_true", help="actually erase and write")
    ap.add_argument("--no-reset", action="store_true",
                    help="do not send reset after a verified flash")
    a = ap.parse_args()

    if a.package:
        if a.restore:
            sys.exit("--restore cannot be combined with --package")
        if a.xbox:
            sys.exit("--xbox cannot be combined with --package")
        raw = a.package.read_bytes()
    else:
        if a.restore and a.xbox:
            sys.exit("--xbox cannot be combined with --restore")
        stock_dat = (
            cp.fetch_public_201(cache_path=DEFAULT_STOCK_CACHE)
            if a.fetch else cp.load_stock_dat(a.base)
        )
        if a.restore:
            stock_app = cp.validate_stock_dat(stock_dat)
            raw = rp.build(stock_dat, stock_app)
            print("mode: RESTORE exact stock v2.01 (section 1 only)")
        else:
            opts = {"xbox": a.xbox} if a.xbox else None
            raw, _ = cp.apply_patch_file(stock_dat, a.patch, opts)
            print(f"mode: PATCH using {a.patch}")
            for name, (default, choices) in cp.patch_options(a.patch).items():
                chosen = (opts or {}).get(name, default)
                print(f"option --{name}: {chosen} (choices: {', '.join(choices)}; default {default})")

    secs, sec = rp.app_section(raw)
    if a.package and len(secs) != 1:
        sys.exit(
            f"refusing --package with {len(secs)} sections: pass a section-1-only .dat "
            "(use --base with a full stock package)"
        )
    plain = rp.extract_app(raw)
    version = sec["id"]
    if version != EXPECTED_VERSION:
        sys.exit(f"refusing package version {version} != expected {EXPECTED_VERSION} (v2.01)")
    if not cp.STOCK_APP_LEN <= len(plain) <= rp.MAX_APP_LEN or len(plain) % rp.BLOCK_BYTES:
        sys.exit(
            f"application length {len(plain):#x} fails the size guard "
            f"(must be a multiple of {rp.BLOCK_BYTES} in [{cp.STOCK_APP_LEN:#x}, {rp.MAX_APP_LEN:#x}])"
        )
    start = sec["offset"] + rp.HEADER_SIZE
    cipher = raw[start:start + sec["length"]]
    print(f"package: version {version}, length {sec['length']:#x}, "
          f"app sha256 {hashlib.sha256(plain).hexdigest()}")

    pad = BootPad(find_device())
    try:
        pid = pad.identify()
        print(f"boot device identify: {pid:#06x}")
        if pid != LOGICAL_PID:
            sys.exit(
                f"refusing: identify {pid:#06x} != {LOGICAL_PID:#06x} "
                "(not an Ultimate 2 Bluetooth controller)"
            )

        print("pre-flight reads:")
        meta = pad.read(META_START, META_LEN, "metadata 0x01017000")
        installed_ver = struct.unpack_from("<I", meta, 0x40)[0]
        print(f"  installed metadata version @0x01017040: {installed_ver}")
        if installed_ver != EXPECTED_VERSION:
            sys.exit(
                f"refusing: controller metadata version is {installed_ver}, expected "
                f"{EXPECTED_VERSION} (v2.01). Update to stock v2.01 using 8BitDo's official "
                "updater first so the companion section matches v2.01."
            )
        persist = pad.read(PERSIST_START, PERSIST_END - PERSIST_START, "persistent records")
        persist_tag = hashlib.sha256(persist).hexdigest()[:12]
        records_backup = BACKUPS_DIR / f"u2bt-controller-records-{persist_tag}.bin"
        if not records_backup.exists():
            cp.atomic_write_bytes(records_backup, persist, mode=0o600)
            print(f"  saved persistent records backup -> {records_backup}")
        current = pad.read(APP_START, len(plain), "current application")
        print(f"  current application {'== package' if current == plain else '!= package'}")

        erase_end = (APP_START + sec["length"] + 0xFFF) & ~0xFFF
        do_reset = not a.no_reset
        print(f"plan: erase [{APP_START:#010x}, {APP_START + sec['length']:#010x}) "
              f"(sectors through {erase_end:#010x}), write {sec['length']:#x} encrypted bytes "
              f"in {-(-sec['length'] // CHUNK)} chunks, read back, save-info "
              f"(length {sec['length']:#x}, version {version})"
              f"{', reset' if do_reset else ''}")
        if not a.execute:
            print("dry run: nothing was erased or written (pass --execute)")
            return 0

        print("erasing...")
        pad.command(CMD_ERASE, addr=APP_START, total=sec["length"], timeout=10.0)
        print("writing...")
        for off in range(0, len(cipher), CHUNK):
            chunk = cipher[off:off + CHUNK]
            pad.command(CMD_WRITE, addr=APP_START + off, length=len(chunk),
                        total=sec["length"], payload=chunk)
            if off % (CHUNK * 256) == 0:
                print(f"\r  {off:#x}/{len(cipher):#x}", end="", flush=True)
        print(f"\r  {len(cipher):#x}/{len(cipher):#x}")

        print("verifying:")
        got = pad.read(APP_START, len(plain), "application readback")
        if got != plain:
            bad = next(i for i in range(len(plain)) if got[i] != plain[i])
            sys.exit(
                f"VERIFY FAILED at {APP_START + bad:#010x}: "
                f"got {got[bad]:#04x}, want {plain[bad]:#04x}. "
                "save-info was NOT sent; stay in boot mode and reflash stock."
            )
        got_persist = pad.read(PERSIST_START, PERSIST_END - PERSIST_START, "persistent records")
        if got_persist != persist:
            sys.exit("VERIFY FAILED: persistent records changed during flash! "
                     "save-info was NOT sent.")
        print("  application and persistent records verified")

        pad.command(CMD_SAVE, length=8, total=8,
                    payload=struct.pack("<II", sec["length"], version))
        print("save-info OK")
        meta_after = pad.read(META_START, META_LEN)
        print(f"  metadata version word @0x01017040: {meta_after[0x40:0x44].hex(' ')} "
              f"({'unchanged' if meta_after == meta else 'changed'})")
        got_persist_after = pad.read(PERSIST_START, PERSIST_END - PERSIST_START)
        if got_persist_after != persist:
            sys.exit("VERIFY FAILED: persistent records changed after save-info!")

        if do_reset:
            try:
                pad.command(CMD_RESET, length=0, total=0, retries=1)
            except Exception:
                # Bootloader often resets USB before echoing CMD_RESET.
                pass
            print("reset sent")
        return 0
    finally:
        pad.close()


if __name__ == "__main__":
    sys.exit(main())
