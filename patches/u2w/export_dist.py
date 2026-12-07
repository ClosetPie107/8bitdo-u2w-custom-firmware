#!/usr/bin/env python3
"""Build the public dist/ patch for one variant with all Xbox BLE identities.

Runs build.py once per --xbox choice (--xbox-series, --xbox-modern for Elite
0b22, and default build for Elite 0b05), keeps the sections all builds share
once, and stores the differing sections per choice under "options" -> "xbox".
tools/flash.py picks one with --xbox series|elite|elite-legacy (default series).
Every choice is replayed onto stock and checked against the image build.py
produced.
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
import tempfile
from pathlib import Path

PATCHES = Path(__file__).resolve().parent
ROOT = PATCHES.parent.parent
sys.path.insert(0, str(ROOT / "tools"))

from u2w_boot import apply_patch_file, load_stock_image, sha256  # noqa: E402

CHOICES = {"series": ["--xbox-series"], "elite": ["--xbox-modern"], "elite-legacy": []}
DEFAULT = "series"


def build(base: Path, variant: str, extra: list[str], out: Path) -> dict:
    subprocess.run(
        [sys.executable, str(PATCHES / "build.py"), "--base", str(base), "--variant", variant,
         *extra, "--export-patch", str(out)],
        check=True, stdout=subprocess.DEVNULL,
    )
    return json.loads(out.read_text())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--base", type=Path, required=True, help="stock U2W v1.10 image")
    ap.add_argument("--variant", choices=("switch2", "switch1"), required=True)
    ap.add_argument("--out", type=Path, required=True)
    args = ap.parse_args()

    with tempfile.TemporaryDirectory() as tmp:
        docs = {c: build(args.base, args.variant, extra, Path(tmp) / f"{c}.json")
                for c, extra in CHOICES.items()}

    secs = {c: {s["name"]: s for s in d["sections"]} for c, d in docs.items()}
    names = list(dict.fromkeys(n for c in CHOICES for n in secs[c]))
    shared = [secs[DEFAULT][n] for n in names
              if all(n in secs[c] and secs[c][n] == secs[DEFAULT][n] for c in CHOICES)]
    shared_names = {s["name"] for s in shared}

    doc = {k: v for k, v in docs[DEFAULT].items() if k != "sections"}
    doc["sections"] = shared
    doc["options"] = {
        "xbox": {
            "default": DEFAULT,
            "choices": {
                c: {
                    "sections": [s for n, s in secs[c].items() if n not in shared_names],
                    "patched_image_sha256": docs[c]["patched_image_sha256"],
                }
                for c in CHOICES
            },
        }
    }
    args.out.write_text(json.dumps(doc, indent=2) + "\n")

    stock = load_stock_image(args.base)
    for c in CHOICES:
        patched, tail = apply_patch_file(stock, args.out, {"xbox": c})
        got = sha256(patched)
        assert got == docs[c]["patched_image_sha256"], (c, got)
        assert (sha256(tail) if tail else None) == docs[c].get("patched_tail_sha256"), (c, tail)
        print(f"{args.variant} xbox={c}: {got}" + (f" (tail {sha256(tail)[:12]}…)" if tail else ""))
    def_patched, def_tail = apply_patch_file(stock, args.out)
    assert sha256(def_patched) == docs[DEFAULT]["patched_image_sha256"]
    assert (sha256(def_tail) if def_tail else None) == docs[DEFAULT].get("patched_tail_sha256")
    print(f"wrote {args.out} (default xbox={DEFAULT}; option sections: "
          f"{sorted(n for n in names if n not in shared_names)})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
