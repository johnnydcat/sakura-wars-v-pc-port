#!/usr/bin/env python3
"""Downloads (or only checks) what a release package is made of besides this repository: installer/pins.py.

    installer/fetch_deps.py --dir DIR [--only KEY,...] [--offline]

Every file is checked against its SHA-256; a file already in DIR with the right SHA-256 is not downloaded again
(the pipeline keeps DIR in its cache; a developer can point --dir at a folder of earlier downloads). The LLVM
archive is also unpacked in part, to DIR/clang+llvm-...-windows-msvc (bin/clang.exe, bin/lld-link.exe, the
builtin headers, and LLVM's LICENSE.TXT (pinned on its own: the archive has none at its top): what installer/package.py --llvm-win needs; zstd with --long=31, about 1 GB of
memory). --offline downloads nothing and fails on a missing file. Prints, at the end, the package.py arguments
that use DIR. Standard library only (and the zstd and tar programs for the LLVM archive).
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import pins  # noqa: E402


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for c in iter(lambda: f.read(1 << 22), b""):
            h.update(c)
    return h.hexdigest()


def fetch(d, key, offline):
    name, url, want = pins.FILES[key]
    sub = d / "pbs-licences" if key.startswith("pbs-licence:") else d
    sub.mkdir(parents=True, exist_ok=True)
    path = sub / name
    if path.is_file() and sha256(path) == want:
        print(f"fetch_deps: {name}: present, SHA-256 matches")
        return path
    if offline:
        sys.exit(f"fetch_deps: {path} is missing or differs (offline)")
    part = path.with_name(path.name + ".part")
    print(f"fetch_deps: {name} <- {url}", flush=True)
    req = urllib.request.Request(url, headers={"User-Agent": "swv-packaging"})
    with urllib.request.urlopen(req, timeout=120) as r, open(part, "wb") as f:
        shutil.copyfileobj(r, f, 1 << 22)
    got = sha256(part)
    if got != want:
        part.unlink()
        sys.exit(f"fetch_deps: {url}: SHA-256 {got}, expected {want}")
    part.replace(path)
    return path


def unpack_llvm(d, archive, licence):
    out = d / pins.LLVM_WINDOWS_DIR
    if (out / "bin/clang.exe").is_file() and (out / ".unpacked-from").is_file() and \
            (out / ".unpacked-from").read_text().strip() == pins.FILES["llvm-windows"][2]:
        print(f"fetch_deps: {out.name}: unpacked already")
        return out
    shutil.rmtree(out, ignore_errors=True)
    print(f"fetch_deps: unpacking clang.exe, lld-link.exe and the builtin headers from {archive.name}", flush=True)
    zstd = subprocess.Popen(["zstd", "-dc", "--long=31", str(archive)], stdout=subprocess.PIPE)
    top = pins.LLVM_WINDOWS_DIR
    r = subprocess.run(["tar", "-x", "-C", str(d), "--wildcards", f"{top}/bin/clang.exe", f"{top}/bin/lld-link.exe",
                        f"{top}/lib/clang/*/include/*"], stdin=zstd.stdout)
    zstd.stdout.close()
    if zstd.wait() != 0 or r.returncode != 0 or not (out / "bin/clang.exe").is_file():
        sys.exit("fetch_deps: unpacking the LLVM archive failed (needs zstd and tar)")
    shutil.copy(licence, out / "LICENSE.TXT")   # (the archive has no licence file at its top)
    (out / ".unpacked-from").write_text(pins.FILES["llvm-windows"][2] + "\n")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--dir", required=True, type=Path)
    ap.add_argument("--only", help="comma-separated keys of installer/pins.py FILES (prefix match: pbs-licence)")
    ap.add_argument("--offline", action="store_true")
    a = ap.parse_args()
    d = a.dir.resolve()
    keys = list(pins.FILES)
    if a.only:
        want = a.only.split(",")
        keys = [k for k in keys if any(k == w or k.startswith(w + ":") for w in want)]
    got = {k: fetch(d, k, a.offline) for k in keys}
    if "llvm-windows" in got:
        unpack_llvm(d, got["llvm-windows"], got.get("llvm-licence") or fetch(d, "llvm-licence", a.offline))
    print("fetch_deps: all files present and checked. package.py arguments:")
    print(f"  --downloads {d}")


if __name__ == "__main__":
    main()
