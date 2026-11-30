#!/usr/bin/env python3
"""Checks that the Wii common key is nowhere in the repository or in a release artifact, without knowing it.

    installer/keyscan.py tree              tracked + untracked-not-ignored files of the working tree (and submodules)
    installer/keyscan.py history           every object in the git object store (blobs, commit and tag messages),
                                           and for each hit the commits whose tree contains it
    installer/keyscan.py paths PATH...     the named files and directory trees (e.g. an unpacked artifact)

Exit code 0: nothing found. 1: the key was found (the places are printed, never the key). 2: error.

The scanner (installer/src/keyscan.c) does not contain the key. It hashes every 16-byte window of every file,
and every way text could spell 16 bytes (hex with the usual separators and prefixes, decimal lists, base64),
and compares with the key's SHA-256 fingerprint (installer/src/key_fingerprint.h). It cannot look into
compressed data, so archives are scanned unpacked. Every run first proves the scanner on a random 16-byte
value written in each form (self_test). installer/package.py runs the same scan over everything it ships.
"""
import base64
import hashlib
import os
import subprocess
import sys
import tempfile
from pathlib import Path

INST = Path(__file__).resolve().parent
PORT = INST.parent


def build(workdir):
    """Compiles the scanner for the build machine; returns its path."""
    workdir = Path(workdir)
    workdir.mkdir(parents=True, exist_ok=True)
    exe = workdir / "keyscan"
    srcs = [INST / "src" / "keyscan.c", INST / "src" / "crypto.c"]
    deps = srcs + [INST / "src" / "key_fingerprint.h", INST / "src" / "crypto.h"]
    if not exe.exists() or any(d.stat().st_mtime > exe.stat().st_mtime for d in deps):
        subprocess.run([os.environ.get("CC", "cc"), "-O2", "-pthread", "-D_FILE_OFFSET_BITS=64", "-o", str(exe), *map(str, srcs)], check=True)
    return exe


def scan(exe, files, env=None):
    """Runs the scanner over files. Returns the list of hit lines; raises on a read error."""
    data = b"\0".join(os.fsencode(str(f)) for f in files) + b"\0"
    r = subprocess.run([str(exe), "-0"], input=data, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    if r.returncode not in (0, 1):
        raise RuntimeError("keyscan failed: " + r.stderr.decode(errors="replace"))
    hits = r.stdout.decode(errors="replace").splitlines()
    if (r.returncode == 1) != bool(hits):
        raise RuntimeError("keyscan: exit code and output disagree")
    return hits


def self_test(exe, workdir):
    """Proves that the scanner finds a 16-byte value in every form it claims, using a random value."""
    k = os.urandom(16)
    while k[0] == 0 or k[15] == 0:  # the "clean" file below would then contain the value itself (1 run in 128)
        k = os.urandom(16)
    env = {**os.environ, "KEYSCAN_TEST_SHA256": hashlib.sha256(k).hexdigest()}
    pad = os.urandom(5 << 20)  # larger than one scan segment, so that the segment boundary is exercised
    cases = {
        "raw": b"abc" + k + b"def",
        "raw-at-segment-boundary": pad[: (4 << 20) - 7] + k + pad[:100],
        "hex-lower": b"key = " + k.hex().encode() + b"\n",
        "hex-upper-at-odd-offset": b"f" + k.hex().upper().encode(),
        "hex-c-array": b"{" + ", ".join(f"0x{b:02x}" for b in k).encode() + b"}",
        "hex-c-array-wrapped": (", ".join(f"0x{b:02X}" for b in k[:8]) + ",\n      " + ", ".join(f"0x{b:02X}" for b in k[8:])).encode(),
        "hex-escapes": "".join(f"\\x{b:02x}" for b in k).encode(),
        "hex-colons": ":".join(f"{b:02x}" for b in k).encode(),
        "hex-utf16": k.hex().encode("utf-16-le"),
        "hex-at-segment-boundary": pad[: (4 << 20) - 9] + b" " + k.hex().encode() + b" ",
        "decimal": ("{" + ", ".join(str(b) for b in k) + "}").encode(),
        "base64": base64.b64encode(k),
        "base64-phase1": base64.b64encode(b"\x01" + k + b"\x02\x03"),
        "base64-phase2": base64.b64encode(b"\x01\x02" + k + b"\x03"),
        "base64-url": base64.urlsafe_b64encode(k),
    }
    d = Path(tempfile.mkdtemp(prefix="selftest-", dir=workdir))
    try:
        files = []
        for name, content in cases.items():
            (d / name).write_bytes(content)
            files.append(d / name)
        (d / "clean").write_bytes(pad + k[:15] + b"\0" + k[1:])
        hits = scan(exe, files + [d / "clean"], env)
        found = {Path(h.split(": the key as ")[0]).name for h in hits}
        missed = sorted(set(cases) - found)
        if missed or "clean" in found:
            raise RuntimeError(f"keyscan self test failed: not detected {missed}, false positive {'clean' in found}")
        if scan(exe, files):  # with the real fingerprint the random value must not match
            raise RuntimeError("keyscan self test failed: random value matched the real fingerprint")
    finally:
        for f in d.iterdir():
            f.unlink()
        d.rmdir()
    return len(cases)


def walk(paths):
    out = []
    for p in map(Path, paths):
        if p.is_dir():
            for root, _dirs, files in os.walk(p):
                out += [Path(root) / f for f in files if not (Path(root) / f).is_symlink()]
        else:
            out.append(p)
    return out


def git(*args, cwd=PORT, input=None):
    return subprocess.run(["git", *args], cwd=cwd, input=input, stdout=subprocess.PIPE, check=True).stdout


def tree_files():
    names = git("ls-files", "-z", "--recurse-submodules").split(b"\0")
    names += git("ls-files", "-z", "--others", "--exclude-standard").split(b"\0")
    return [f for f in (PORT / os.fsdecode(n) for n in names if n) if f.is_file() and not f.is_symlink()]


def history(exe, workdir):
    """Scans every object of the object store. Returns (number of objects, {object id: [hit forms]}, {object id: [(commit, path)]})."""
    objs = [l.split() for l in git("cat-file", "--batch-all-objects", "--batch-check", "--unordered").decode().splitlines()]
    objs = [(o[0], o[1]) for o in objs if o[1] in ("blob", "commit", "tag")]
    d = Path(tempfile.mkdtemp(prefix="objects-", dir=workdir))
    try:
        p = subprocess.Popen(["git", "cat-file", "--batch"], cwd=PORT, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        for oid, _t in objs:
            p.stdin.write(oid.encode() + b"\n")
            p.stdin.flush()
            size = int(p.stdout.readline().split()[2])
            (d / oid).write_bytes(p.stdout.read(size))
            p.stdout.read(1)
        p.stdin.close()
        p.wait()
        hits = {}
        for h in scan(exe, [d / oid for oid, _t in objs]):
            path, what = h.split(": the key as ")
            hits.setdefault(Path(path).name, []).append(what)
    finally:
        for f in d.iterdir():
            f.unlink()
        d.rmdir()
    where = {}
    if hits:
        commits = git("rev-list", "--all", "--reflog").decode().split()
        for c in commits:
            if c in hits:
                where.setdefault(c, []).append((c, "(commit message)"))
            for line in git("ls-tree", "-r", "-z", c).split(b"\0"):
                if not line:
                    continue
                meta, name = line.split(b"\t", 1)
                oid = meta.split()[2].decode()
                if oid in hits:
                    where.setdefault(oid, []).append((c, os.fsdecode(name)))
        for oid in hits:
            where.setdefault(oid, [])
    return len(objs), hits, where


def main():
    if len(sys.argv) < 2 or sys.argv[1] not in ("tree", "history", "paths") or (sys.argv[1] == "paths" and len(sys.argv) < 3):
        print(__doc__)
        return 2
    work = Path(os.environ.get("KEYSCAN_WORK", PORT / "build-keyscan"))
    exe = build(work)
    n = self_test(exe, work)
    print(f"keyscan: self test passed ({n} forms of a random 16-byte value detected)")
    mode = sys.argv[1]
    if mode == "history":
        count, hits, where = history(exe, work)
        print(f"keyscan: {count} git objects (blobs, commits, tags; reachable or not)")
        for oid, forms in hits.items():
            print(f"object {oid}: the key as {'; '.join(forms)}")
            if not where[oid]:
                print("    not in the tree of any commit reachable from a ref or reflog (dangling object)")
            for c, path in where[oid]:
                subject = git("log", "-1", "--format=%h %s", c).decode().strip()
                print(f"    {path}  in commit {subject}")
        if hits:
            commits = sorted({c for v in where.values() for c, _p in v})
            order = [c for c in git("rev-list", "--all", "--reflog", "--topo-order", "--reverse").decode().split() if c in commits]
            print(f"\n{len(order)} commit(s) whose tree (or message) contains the key, oldest first:")
            for c in order:
                refs = git("branch", "-a", "--contains", c, "--format=%(refname:short)").decode().split()
                print("    " + git("log", "-1", "--format=%h %ad %s", "--date=short", c).decode().strip() + f"   [on: {', '.join(refs) or 'no branch'}]")
        ok = not hits
    else:
        files = tree_files() if mode == "tree" else walk(sys.argv[2:])
        hits = scan(exe, files)
        print(f"keyscan: {len(files)} files, {sum(f.stat().st_size for f in files) / 1e6:.1f} MB")
        for h in hits:
            print("    " + h)
        ok = not hits
    print("keyscan: the Wii common key was NOT found" if ok else "keyscan: THE WII COMMON KEY WAS FOUND")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
