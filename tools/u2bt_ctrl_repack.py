#!/usr/bin/env python3
"""Repack Ultimate 2 Bluetooth controller (type 97) firmware with a modified app.

The type 97 package has two 28-byte-header sections:

  0: id 4,   addr 0x40004000, len 0x2200,  pid 0x6010 (unidentified, never rebuilt)
  1: id 201, addr 0x01018000, len 0x20c00, pid 0x600f (Cortex-M0 application,
     Yichip cipher)

This tool decrypts and re-encrypts section 1 only. By default it emits a
section-1-only package, so a flash never touches the section 0 target
(the updater writes it to the separate 0x40000000 region).

Safety guards:
  * the application must be a whole number of 512-byte cipher blocks and at
    most 0x24000 bytes: app-mode updates stage at 0x01058000 and the
    persistent records begin at 0x0107c000;
  * the output is decrypted again and compared with the input application.

Usage:
    # Byte-identical round trip of the stock package:
    python3 tools/u2bt_ctrl_repack.py firmware/u2-type97-2.01.dat --self-test

    # Extract the plaintext application:
    python3 tools/u2bt_ctrl_repack.py firmware/u2-type97-2.01.dat --extract app.bin

    # Repack a modified application (section 1 only):
    python3 tools/u2bt_ctrl_repack.py firmware/u2-type97-2.01.dat \
        --app app_patched.bin -o u2bt-ctrl-patched.dat

The Yichip cipher below is from 8CryptDo v2.0
(https://github.com/aeromodes/8cryptdo), Copyright 2026 AeroModes, MIT License.
"""

import argparse
import hashlib
from pathlib import Path
import struct
import sys

HEADER_SIZE = 28
BLOCK = 128                      # words per chaining block
BLOCK_BYTES = BLOCK * 4
APP_ADDR = 0x01018000
APP_PID = 0x600F
MAX_APP_LEN = 0x24000            # staging 0x01058000 .. persistent records 0x0107c000
UINT32_MAX = 0xFFFFFFFF

SEED_TABLE = (
    0xF428, 0x50C3, 0x3071, 0x722A, 0x848D, 0x0DD7, 0x5B3E, 0x56EF, 0x3AD3,
    0x510A, 0x0147, 0x417A, 0x886C, 0x12AE, 0x3C9C, 0x5DD3, 0x2D6E, 0x615B,
    0xD68B, 0x5BCC, 0xD3E3, 0x2D48, 0xC15B, 0xA342, 0x5E54, 0x4D90, 0xAF30,
    0x7A74, 0x05A8, 0x5E0B, 0x53B4, 0xC56A, 0xDB56, 0x6F88, 0x367E, 0x3814,
    0x4E53, 0x184E, 0x2227, 0x0024, 0x7705, 0x4FD0, 0x42AE, 0x71C5, 0x5004,
    0xBFF0, 0x1E71, 0x3330, 0xF02A, 0x470B, 0x4142, 0x2EA0, 0x56EC, 0x424F,
    0x7982, 0x1361, 0xD7C3, 0x0DC8, 0x1552, 0x5537, 0xA2B9, 0x4E96, 0x7243,
    0xA00A, 0xC620, 0xED93, 0xE24F, 0x82DC, 0x0BE4, 0x240B, 0x7118, 0xDD34,
    0xF0D2, 0xE406, 0x7F07, 0xF800, 0x327B, 0xDB9C, 0x547A, 0xFCC2, 0x8835,
    0x539A, 0x320D, 0xF492, 0xE6EC, 0x26BC, 0x6FC3, 0xA9C8, 0x00E9, 0xC11B,
    0xD224, 0x199A, 0x2484, 0x1F47, 0xCE36, 0x2F14, 0x9972, 0x6801, 0x6C86,
    0x5C33, 0x8274, 0x0E1F, 0xF5F6, 0x885F, 0x02B3, 0x9605, 0x39BC, 0xDBBD,
    0x9E2D, 0xED7D, 0x5968, 0xE436, 0xA8DD, 0x1981, 0x5B9A, 0x93F4, 0x91D5,
    0x4CBE, 0x5CFC, 0x8FC3, 0x1484, 0x101C, 0x4251, 0x17BF, 0xFB91, 0xF156,
    0x0B4A, 0x2205, 0x949F, 0x1E4E, 0xC9F0, 0xB66C, 0xACCF, 0x5C44, 0xE3BB,
    0x5BFD, 0xF3EC, 0xA47C, 0x6BC8, 0x46B3, 0xB5CD, 0xD223, 0x7022, 0x046F,
    0xB7C8, 0x0B51, 0xD416, 0x5041, 0x95D1, 0xB7F0, 0x456F, 0xEC16, 0xE119,
    0x8BD4, 0x43AD, 0xC04F, 0x16B2, 0x802D, 0xD7E2, 0x16AC, 0x833F, 0x1660,
    0x993E, 0xD4F4, 0x9AC7, 0xE9A1, 0x12A5, 0x0504, 0x931E, 0xECC2, 0x157D,
    0xE013, 0x8562, 0x8693, 0x9237, 0xD7F7, 0xC59D, 0xEAC2, 0x7CD0, 0xBA88,
    0x5BD1, 0x09B5, 0x9C15, 0xACC0, 0xAA02, 0x0FDE, 0x434D, 0xE9E5, 0x8BE7,
    0x601E, 0x8B55, 0x2E39, 0x1C1D, 0x0CDC, 0x1E81, 0xE405, 0x82AF, 0xF6C2,
    0x53E9, 0x3E0A, 0x09DD, 0x173E, 0xA207, 0xD23D, 0x5DDF, 0x182E, 0x1A62,
    0xC02E, 0xEDB9, 0x0D6A, 0x6687, 0x37B4, 0x1EDC, 0xEACD, 0xC515, 0x495B,
    0x39B2, 0x9972, 0x9E49, 0xAC4E, 0xD364, 0x96B7, 0xBBB5, 0x412E, 0x8BB7,
    0xA647, 0x3A9C, 0x93CF, 0x0AD3, 0x388C, 0x9C1C, 0x8268, 0x0BCD, 0xC814,
    0x6521, 0x608A, 0x7120, 0xDBCA, 0xD2D0, 0xFA37, 0xC9A5, 0x56C8, 0x2066,
    0xF8C9, 0x1872, 0x352B, 0x1908, 0x991E, 0xA478, 0x45A3, 0x0E8C, 0x2486,
    0xE293, 0x8D55, 0x2912, 0x2129
)


def rotr(x, r):
    r &= 31
    x &= UINT32_MAX
    return ((x >> r) | (x << (32 - r))) & UINT32_MAX if r else x


# Yichip parameters (8CryptDo).
STEP = 0xEE97FAFA
CHAIN_ROT = 18
MASK_ROT = 16
A_MUL = 0x01200210
MIRROR_XOR = 0xF9
INDEX_XOR = ((0x00, 0x82, 0x83, 0x81, 0x03, 0x81, 0x83, 0x81),
             (0x86, 0x83, 0x81, 0x82, 0x03, 0x05, 0x82, 0x82))


def _seed_index(e):
    return e ^ INDEX_XOR[e >> 7][e & 7]


def _keystream(block, pos):
    base = (block * A_MUL + (block >> 8)) & UINT32_MAX
    e = (block + (block >> 8)) & 0xFF
    key = (SEED_TABLE[_seed_index(e)] << 16) | SEED_TABLE[_seed_index(e ^ MIRROR_XOR)]
    return ((base + pos * STEP) & UINT32_MAX) ^ rotr(key, MASK_ROT * pos)


def decrypt(payload: bytes) -> bytes:
    n = len(payload) // 4
    C = struct.unpack(f"<{n}I", payload[:n * 4])
    P = []
    for i, c in enumerate(C):
        block, pos = divmod(i, BLOCK)
        d = c if pos == 0 else c ^ rotr(C[i - 1], CHAIN_ROT)
        P.append(d ^ _keystream(block, pos))
    return struct.pack(f"<{n}I", *P) + payload[n * 4:]


def encrypt(plain: bytes) -> bytes:
    if len(plain) % 4:
        raise ValueError("plaintext must be a multiple of 4 bytes")
    n = len(plain) // 4
    P = struct.unpack(f"<{n}I", plain)
    C = []
    for i, p in enumerate(P):
        block, pos = divmod(i, BLOCK)
        d = p ^ _keystream(block, pos)
        C.append(d if pos == 0 else d ^ rotr(C[i - 1], CHAIN_ROT))
    return struct.pack(f"<{n}I", *C)


def parse_sections(raw: bytes):
    secs, off = [], 0
    while off + HEADER_SIZE <= len(raw):
        sid, addr, length, pid = struct.unpack_from("<IIII", raw, off)
        if length == 0 or off + HEADER_SIZE + length > len(raw):
            break
        secs.append(dict(offset=off, id=sid, addr=addr, length=length, pid=pid,
                         header=raw[off:off + HEADER_SIZE]))
        off += HEADER_SIZE + length
    if off != len(raw):
        raise ValueError(f"trailing or malformed data at offset 0x{off:x}")
    return secs


def app_section(raw: bytes):
    secs = parse_sections(raw)
    apps = [s for s in secs if s["addr"] == APP_ADDR and s["pid"] == APP_PID]
    if len(apps) != 1:
        raise ValueError("expected exactly one type 97 application section "
                         f"(addr 0x{APP_ADDR:08x}, pid 0x{APP_PID:04x})")
    return secs, apps[0]


def extract_app(raw: bytes) -> bytes:
    _, s = app_section(raw)
    start = s["offset"] + HEADER_SIZE
    return decrypt(raw[start:start + s["length"]])


def build(base_raw: bytes, app: bytes, version=None, keep_section0=False) -> bytes:
    secs, s = app_section(base_raw)
    if len(app) % BLOCK_BYTES:
        raise ValueError(f"application length 0x{len(app):x} is not a multiple "
                         f"of {BLOCK_BYTES} bytes; pad it")
    if not 0 < len(app) <= MAX_APP_LEN:
        raise ValueError(f"application length 0x{len(app):x} exceeds 0x{MAX_APP_LEN:x}")
    header = bytearray(s["header"])
    struct.pack_into("<I", header, 8, len(app))
    if version is not None:
        struct.pack_into("<I", header, 0, version)
    section = bytes(header) + encrypt(app)
    out = b""
    if keep_section0:
        for other in secs:
            if other is s:
                break
            out += base_raw[other["offset"]:other["offset"] + HEADER_SIZE + other["length"]]
    out += section
    if extract_app(out) != app:
        raise AssertionError("self-verification failed: decrypted output differs")
    return out


def sha(b):
    return hashlib.sha256(b).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("base", type=Path, help="stock type 97 .dat")
    ap.add_argument("--self-test", action="store_true",
                    help="decrypt and re-encrypt; require a byte-identical package")
    ap.add_argument("--extract", type=Path, help="write the plaintext application")
    ap.add_argument("--app", type=Path, help="modified plaintext application")
    ap.add_argument("-o", "--output", type=Path, help="output .dat")
    ap.add_argument("--version", type=lambda s: int(s, 0),
                    help="override the section 1 version field")
    ap.add_argument("--keep-section0", action="store_true",
                    help="also copy section 0 unchanged (not recommended)")
    a = ap.parse_args()
    raw = a.base.read_bytes()
    secs, s = app_section(raw)
    for x in secs:
        print(f"section @0x{x['offset']:05x}: id={x['id']} addr=0x{x['addr']:08x} "
              f"len=0x{x['length']:x} pid=0x{x['pid']:04x}")
    app = extract_app(raw)
    print(f"application: 0x{len(app):x} bytes, sha256 {sha(app)}")

    if a.self_test:
        rebuilt = build(raw, app, keep_section0=True)
        if rebuilt != raw:
            sys.exit("SELF-TEST FAILED: rebuilt package differs from stock")
        print(f"self-test OK: rebuilt package is byte-identical ({len(raw)} bytes)")
    if a.extract:
        a.extract.write_bytes(app)
        print(f"wrote {a.extract}")
    if a.app:
        if not a.output:
            sys.exit("--app requires -o")
        new = a.app.read_bytes()
        out = build(raw, new, a.version, a.keep_section0)
        a.output.write_bytes(out)
        diff = sum(1 for x, y in zip(app, new) if x != y) + abs(len(app) - len(new))
        print(f"wrote {a.output}: {len(out)} bytes, app sha256 {sha(new)}, "
              f"{diff} byte(s) differ from stock, "
              f"{'2 sections' if a.keep_section0 else 'section 1 only'}")


if __name__ == "__main__":
    main()
