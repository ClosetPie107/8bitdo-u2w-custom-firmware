#!/usr/bin/env python3
"""Shared patch layout, verification, and 8BitDo API fetch helpers for U2BT controller (type 97).

Contains no proprietary 8BitDo firmware bytes — only pinned SHA-256 verification hashes,
our Elite Series 2 HID Report 1 descriptor, and redistribution-safe JSON patch application.
"""

from __future__ import annotations

import hashlib
import json
import os
import struct
import sys
import tempfile
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import u2bt_ctrl_repack as rp  # noqa: E402

PATCH_FORMAT = "u2bt-ctrl-yc3121-patch-v1"

BASE = rp.APP_ADDR                        # 0x01018000
CAVE = 0x01038C00                         # stock section-1 end (0x20c00 bytes)
STOCK_APP_LEN = CAVE - BASE               # 0x20c00

STOCK_DAT_SHA256 = "313f4ce6e21cdbc5aa4e4402dc70080bdbfee5d499cf7aa99f1db29a1306964b"
STOCK_APP_SHA256 = "e1b3ea0876e2eec43c6945e8380564869e531db5305747eeef1699838b01522c"

SDP_ADDR, SDP_LEN = 0x01037A11, 0x2D9     # stock mode-3 SDP blob (HID + PnP records)
SDP_PTR_LIT = 0x01028E08                  # literal: blob address (SET_SDP + log)
SDP_LEN_ADDS = (0x01028CC6, 0x01028CD4)   # `adds r1, #0xb0` after ldr r1, =0x229
DESC_OFF, DESC_LEN = 0xE3, 306            # HID descriptor inside the stock SDP blob
DESC_TAIL = 140                           # stock reports 2/3/4, kept verbatim
SDP_LEN_FIELDS = (0x0D, 0xD8, 0xDB, 0xE0)
PNP_OFF = 0x01037CD3 - 0x01037A11         # 09 02 02 09 <pid be>

# Report 1, 38 data bytes (39 with report ID 0x01). Byte n here = SDL data[n].
#  1-8  X Y Z Rz u16 (Z/Rz right stick, as Android and SDL expect)
#  9-12 Brake (LT), Accelerator (RT): 10 bits + 6 pad each
#  13   hat nibble + pad
#  14-15 Buttons 1-15 (sparse Xbox BT layout) + pad
#  16   Consumer Record (share) + pad
#  17   Consumer Assign Selection: paddles P1..P4 nibble + pad
#  18   Buttons 21-24: same paddles + pad
#  19   Consumer Order Movie: profile (0 = unmapped)
#  20-38 constant
REPORT1 = bytes.fromhex("""
05 01 09 05 a1 01 85 01
09 30 09 31 09 32 09 35 15 00 27 ff ff 00 00 95 04 75 10 81 02
05 02 09 c5 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03
05 02 09 c4 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03
05 01 09 39 15 01 25 08 75 04 95 01 81 42
75 04 95 01 15 00 25 00 81 03
05 09 19 01 29 0f 15 00 25 01 75 01 95 0f 81 02
15 00 25 00 75 01 95 01 81 03
05 0c 0a b2 00 15 00 25 01 95 01 75 01 81 02
15 00 25 00 75 07 95 01 81 03
05 0c 0a 81 00 15 00 25 0f 75 04 95 01 81 02
15 00 25 00 75 04 95 01 81 03
05 09 19 15 29 18 15 00 25 01 75 01 95 04 81 02
15 00 25 00 75 04 95 01 81 03
05 0c 0a 85 00 15 00 26 ff 00 75 08 95 01 81 02
15 00 25 00 75 08 95 13 81 03
""")

# Report 1 for Xbox One S (045e:02fd, fw 4.8+), 16 data bytes (17 with report ID
# 0x01; 18 on the wire with HIDP header 0xa1 0x01). Matches the genuine Microsoft
# 045e:02fd fw 4.8+ Report 1 layout (Physical stick collections, Brake/Accelerator
# triggers, Hat with physical range/units, sparse Buttons 1-15, Consumer AC Back).
REPORT1_ONE_S = bytes.fromhex("""
05 01 09 05 a1 01 85 01
09 01 a1 00 09 30 09 31 15 00 27 ff ff 00 00 95 02 75 10 81 02 c0
09 01 a1 00 09 32 09 35 15 00 27 ff ff 00 00 95 02 75 10 81 02 c0
05 02 09 c5 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03
05 02 09 c4 15 00 26 ff 03 95 01 75 0a 81 02 15 00 25 00 75 06 95 01 81 03
05 01 09 39 15 01 25 08 35 00 46 3b 01 66 14 00 75 04 95 01 81 42
75 04 95 01 15 00 25 00 35 00 45 00 65 00 81 03
05 09 19 01 29 0f 15 00 25 01 75 01 95 0f 81 02
15 00 25 00 75 01 95 01 81 03
05 0c 0a 24 02 15 00 25 01 95 01 75 01 81 02
15 00 25 00 75 07 95 01 81 03
""")

PNP_PID_ELITE = bytes.fromhex("0b05")
PNP_PID_ONE_S = bytes.fromhex("02fd")


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def atomic_write_bytes(path: Path, data: bytes, *, mode: int = 0o644) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=f".{path.name}.", dir=path.parent)
    tmp_path = Path(tmp_name)
    try:
        os.chmod(tmp_path, mode)
        with os.fdopen(fd, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        os.replace(tmp_path, path)
    except Exception:
        try:
            tmp_path.unlink(missing_ok=True)
        except Exception:
            pass
        raise


def fetch_public_201(*, cache_path: Path | None = None) -> bytes:
    """Download stock public v2.01 (type 97) .dat directly from 8BitDo's official API."""
    if cache_path is not None and cache_path.is_file():
        cached = cache_path.read_bytes()
        if sha256(cached) == STOCK_DAT_SHA256:
            return cached

    ua = "Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36"
    sel_req = urllib.request.Request(
        "https://support.8bitdo.com/restapi/link/v1/client/firmware/select",
        data=json.dumps({"firmware_type": 97, "beta": 0}).encode("utf-8"),
        headers={"Content-Type": "application/json", "User-Agent": ua},
    )
    with urllib.request.urlopen(sel_req, timeout=20) as resp:
        info = json.loads(resp.read().decode("utf-8"))
    items = info.get("data") or info.get("list") or []
    if not items:
        raise RuntimeError(f"Unexpected 8BitDo API response: {info}")

    chosen = None
    for item in items:
        ver_s = str(item.get("file_version") or item.get("version") or "").lstrip("vV")
        if ver_s == "2.01":
            chosen = item
            break
    if chosen is None:
        available = [str(i.get("file_version") or i.get("version") or "?") for i in items]
        raise RuntimeError(
            f"Pinned stock v2.01 not found in 8BitDo API (available: {available}). "
            "Provide a local stock v2.01 .dat via --base."
        )

    url = chosen.get("fileURL") or chosen.get("filePathName") or chosen.get("url")
    if not url:
        raise RuntimeError(f"No download URL in 8BitDo API item: {chosen}")
    if not url.startswith("http"):
        url = "https://support.8bitdo.com" + ("" if url.startswith("/") else "/") + url
    print(f"Fetching stock public firmware v2.01 from {url}...")
    dl_req = urllib.request.Request(url, headers={"User-Agent": ua})
    with urllib.request.urlopen(dl_req, timeout=30) as resp:
        raw = resp.read()
    actual = sha256(raw)
    if actual != STOCK_DAT_SHA256:
        raise ValueError(
            f"Downloaded .dat SHA-256 mismatch: {actual} != {STOCK_DAT_SHA256}\n"
            "  If 8BitDo updated their download archive, pass a local stock v2.01 .dat via --base."
        )
    validate_stock_dat(raw)
    if cache_path is not None:
        atomic_write_bytes(cache_path, raw)
    return raw


def validate_stock_dat(raw: bytes) -> bytes:
    """Validate a stock type 97 v2.01 .dat and return its plaintext application."""
    if sha256(raw) != STOCK_DAT_SHA256:
        raise ValueError(
            f"Stock .dat SHA-256 mismatch: {sha256(raw)} != {STOCK_DAT_SHA256}"
        )
    app = rp.extract_app(raw)
    if len(app) != STOCK_APP_LEN or sha256(app) != STOCK_APP_SHA256:
        raise ValueError(
            f"Stock app mismatch: len={len(app):#x}, sha256={sha256(app)}"
        )
    return app


def load_stock_dat(path: Path) -> bytes:
    if not path.is_file():
        raise ValueError(f"not a regular file: {path}")
    raw = path.read_bytes()
    validate_stock_dat(raw)
    return raw


REPORT2_STOCK_HDR = bytes.fromhex("05 01 09 80 85 02 a1 00 09 85")
REPORT2_AC_HOME_HDR = bytes.fromhex("05 0c 09 01 85 02 a1 00 0a 23 02")


def build_sdp(
    stock_blob: bytes,
    report1: bytes = REPORT1,
    pnp_pid: bytes = PNP_PID_ELITE,
    report2_ac_home: bool = False,
) -> bytes:
    """Rewrite mode-3 SDP HID Report 1 descriptor, fix nested lengths, set PnP PID."""
    if len(pnp_pid) != 2:
        raise ValueError(f"PnP PID must be 2 bytes, got {len(pnp_pid)}")
    blob = bytearray(stock_blob)
    desc = bytes(blob[DESC_OFF:DESC_OFF + DESC_LEN])
    if (not desc.startswith(bytes.fromhex("05010905a1018501"))
            or blob[DESC_OFF - 3:DESC_OFF] != bytes.fromhex("260132")):
        raise ValueError("mode 3 HID descriptor not found in stock SDP blob")
    tail = desc[-DESC_TAIL:]
    if not (tail.startswith(REPORT2_STOCK_HDR) and tail.endswith(b"\xc0")):
        raise ValueError("unexpected mode 3 HID descriptor tail")
    if report2_ac_home:
        tail = REPORT2_AC_HOME_HDR + tail[len(REPORT2_STOCK_HDR):]
    new_desc = report1 + tail
    if len(new_desc) in (306, 307):
        raise ValueError("descriptor length would trigger xpadneo's legacy heuristic")
    delta = len(new_desc) - DESC_LEN
    expect = (0x237, 0x13A, 0x137, 0x132)
    for off, old in zip(SDP_LEN_FIELDS, expect):
        tag = 0x26 if off == DESC_OFF - 3 else 0x36
        if blob[off] != tag or int.from_bytes(blob[off + 1:off + 3], "big") != old:
            raise ValueError(f"SDP length field at blob+{off:#x} unexpected")
        blob[off + 1:off + 3] = (old + delta).to_bytes(2, "big")
    blob[DESC_OFF:DESC_OFF + DESC_LEN] = new_desc
    p = PNP_OFF + delta
    if blob[p:p + 6] != bytes.fromhex("0902020902e0"):
        raise ValueError("SDP PnP product ID not found")
    blob[p + 4:p + 6] = pnp_pid
    return bytes(blob)


def apply_patch_bytes(
    app: bytearray,
    addr: int,
    new: bytes,
    what: str,
    *,
    expected_len: int | None = None,
    old: bytes | None = None,
) -> None:
    if not new:
        raise ValueError(f"{what} @ {addr:#010x}: empty patch payload")
    if expected_len is not None and len(new) != expected_len:
        raise ValueError(
            f"{what} @ {addr:#010x}: payload length {len(new)} != expected {expected_len}"
        )
    o = addr - BASE
    if o < 0 or o + len(new) > STOCK_APP_LEN:
        raise ValueError(
            f"{what} @ {addr:#010x}: range [{o:#x}, {o + len(new):#x}) outside stock app [0, {STOCK_APP_LEN:#x})"
        )
    if old is not None:
        if len(old) != len(new):
            raise ValueError(
                f"{what} @ {addr:#010x}: old_hex length {len(old)} != new_hex length {len(new)}"
            )
        if bytes(app[o:o + len(old)]) != old:
            raise ValueError(
                f"{what} @ {addr:#010x}: expected {old.hex(' ')}, "
                f"found {bytes(app[o:o + len(old)]).hex(' ')}"
            )
    app[o:o + len(new)] = new


def patch_options(patch_path: Path) -> dict[str, tuple[str, list[str]]]:
    """Return {option: (default, [choices])} declared by a patch file."""
    doc = json.loads(patch_path.read_text(encoding="utf-8"))
    return {
        name: (opt["default"], list(opt["choices"]))
        for name, opt in (doc.get("options") or {}).items()
    }


def apply_patch_file(
    stock_dat: bytes,
    patch_path: Path,
    options: dict[str, str] | None = None,
) -> tuple[bytes, bytes]:
    """Apply a redistribution-safe u2bt-ctrl-yc3121-patch-v1 JSON file onto stock v2.01 .dat.

    Returns (repacked_section1_dat, patched_plaintext_app).
    """
    stock_app = validate_stock_dat(stock_dat)
    doc = json.loads(patch_path.read_text(encoding="utf-8"))

    if doc.get("format") != PATCH_FORMAT:
        raise ValueError(f"unsupported patch format: {doc.get('format')!r}")
    if doc.get("base_dat_sha256") != STOCK_DAT_SHA256:
        raise ValueError("patch base_dat_sha256 does not match stock v2.01")
    if doc.get("base_app_sha256") != sha256(stock_app):
        raise ValueError("patch base_app_sha256 does not match stock v2.01 app")
    if doc.get("cave_addr") != CAVE:
        raise ValueError(f"unexpected cave_addr {doc.get('cave_addr')!r}")

    declared = doc.get("options") or {}
    requested = dict(options or {})
    for name in requested:
        if name not in declared:
            raise ValueError(f"patch file has no option {name!r}")

    active = doc
    for name, opt in declared.items():
        choice = requested.get(name, opt["default"])
        if choice not in opt["choices"]:
            raise ValueError(
                f"invalid --{name} choice {choice!r} "
                f"(valid: {', '.join(opt['choices'])})"
            )
        active = opt["choices"][choice]

    app = bytearray(stock_app)
    for entry in active["patches"]:
        addr = int(entry["addr"], 0) if isinstance(entry["addr"], str) else int(entry["addr"])
        new = bytes.fromhex(entry["new_hex"])
        expected_len = int(entry["len"]) if "len" in entry else len(new)
        old = bytes.fromhex(entry["old_hex"]) if "old_hex" in entry else None
        apply_patch_bytes(
            app, addr, new, entry.get("what", "patch"),
            expected_len=expected_len, old=old,
        )

    cave = bytes.fromhex(active["cave_hex"])
    report1 = bytes.fromhex(active["report1_hex"])
    pnp_pid = bytes.fromhex(active.get("pnp_pid", PNP_PID_ELITE.hex()))
    report2_ac_home = bool(active.get("report2_ac_home", False))
    o = SDP_ADDR - BASE
    sdp = build_sdp(
        bytes(stock_app[o:o + SDP_LEN]),
        report1,
        pnp_pid=pnp_pid,
        report2_ac_home=report2_ac_home,
    )
    delta = len(sdp) - SDP_LEN
    cave_padded = cave + b"\xff" * (-len(cave) % 4)
    sdp_addr = CAVE + len(cave_padded)
    cave_full = cave_padded + sdp

    apply_patch_bytes(
        app, SDP_PTR_LIT, struct.pack("<I", sdp_addr),
        "mode 3 SDP pointer -> cave copy",
        expected_len=4, old=struct.pack("<I", SDP_ADDR),
    )
    if not 0 <= 0xB0 + delta <= 0xFF:
        raise ValueError("SDP length change does not fit adds imm8")
    for a_ in SDP_LEN_ADDS:
        apply_patch_bytes(
            app, a_, bytes((0xB0 + delta, 0x31)),
            f"mode 3 SDP length {SDP_LEN:#x} -> {len(sdp):#x}",
            expected_len=2, old=bytes((0xB0, 0x31)),
        )

    app += cave_full
    app += b"\xff" * (-len(app) % rp.BLOCK_BYTES)
    if len(app) > rp.MAX_APP_LEN:
        raise ValueError(f"patched application too large ({len(app):#x} > {rp.MAX_APP_LEN:#x})")

    patched_app = bytes(app)
    if len(patched_app) != active.get("patched_app_len"):
        raise ValueError(
            f"patched app length {len(patched_app):#x} != expected {active.get('patched_app_len')!r}"
        )
    if sha256(patched_app) != active.get("patched_app_sha256"):
        raise ValueError(
            f"patched app SHA-256 mismatch: {sha256(patched_app)} != {active.get('patched_app_sha256')}"
        )

    out_dat = rp.build(stock_dat, patched_app)
    return out_dat, patched_app
