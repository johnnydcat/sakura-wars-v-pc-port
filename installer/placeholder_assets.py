#!/usr/bin/env python3
"""Placeholder asset includes for building the port where there is no disc (a release pipeline, a fresh clone).

    installer/placeholder_assets.py DECOMP_DIR            write them (refuses if real ones are there)
    installer/placeholder_assets.py DECOMP_DIR --check    exit 0 if the folder holds placeholders, 1 if real ones, 2 if none

Three game translation units #include byte ranges of the original main.dol (DECOMP/build/SAKENS/include/assets/*.inc,
written by the decomp's own build from the player's dol: seven loading-screen pictures and two more, 58,656 bytes, and
the sound library's envelope attack table, 512 bytes, which platform/compat/src/swv_snd_tables.c includes).
Without the disc they do not exist, and neither the port's build (tools/build_release.sh) nor installer/package.py's
reference compile can run. This writes files of the same names and sizes that hold zeros, taken from the decomp's
public configuration (config/SAKENS/config.yml `extract:` and symbols.txt), plus PLACEHOLDER.txt next to them.

What it means (docs/release.md, "Building without the game"): the platform part, the payload's sources and lists
and the content checks are the same as from real includes; the game objects built with placeholders are only the
packager's reference (never shipped). installer/package.py sees PLACEHOLDER.txt, takes the SHA-1 of the real byte
ranges from its own constant (ASSETS_SHA1) instead of computing it, and leaves the units that include these files out
of the object hash it records (objects_sha256_skip): the player's installer builds them from the player's dol.
A game built with placeholders stops at start (the sound player rejects the zero envelope table); never ship it.
"""
import re
import sys
from pathlib import Path

MARK = "PLACEHOLDER.txt"


def table(decomp):
    cfg = (decomp / "config/SAKENS/config.yml").read_text()
    syms = (decomp / "config/SAKENS/symbols.txt").read_text()
    out = []
    for m in re.finditer(r"- symbol: (\w+)\n\s+binary: \S+\n\s+header: (\S+)", cfg):
        sym, header = m.group(1), m.group(2)
        s = re.search(rf"^{re.escape(sym)} = \.\w+:0x([0-9A-Fa-f]+); // .*size:0x([0-9A-Fa-f]+)", syms, re.M)
        if not s:
            sys.exit(f"placeholder_assets: {sym} not found in symbols.txt")
        out.append((header, int(s.group(2), 16)))
    if not out:
        sys.exit("placeholder_assets: no extract: entries in config/SAKENS/config.yml")
    return out


def state(inc):
    """'placeholder', 'real' or 'none'"""
    if (inc / "assets" / MARK).is_file():
        return "placeholder"
    return "real" if any((inc / "assets").glob("*.inc")) else "none"


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    decomp = Path(sys.argv[1]).resolve()
    inc = decomp / "build/SAKENS/include"
    if "--check" in sys.argv:
        st = state(inc)
        print(st)
        sys.exit({"placeholder": 0, "real": 1, "none": 2}[st])
    if state(inc) == "real":
        sys.exit(f"placeholder_assets: {inc}/assets holds real asset includes (from a dol): not replaced")
    entries = table(decomp)
    for header, size in entries:
        out = inc / header
        out.parent.mkdir(parents=True, exist_ok=True)
        # dtk's format: 0xHH, 16 per line
        lines = []
        for i in range(0, size, 16):
            n = min(16, size - i)
            lines.append(" ".join(["0x00,"] * n))
        out.write_text("\n".join(lines) + "\n")
    (inc / "assets" / MARK).write_text(
        "Placeholder asset includes (zeros), written by installer/placeholder_assets.py for building without the disc.\n"
        "A game built with them stops at start (the sound player rejects the zero envelope table): never ship it.\n")
    print(f"placeholder_assets: {len(entries)} files, {sum(s for _h, s in entries)} bytes of zeros in {inc / 'assets'}")


if __name__ == "__main__":
    main()
