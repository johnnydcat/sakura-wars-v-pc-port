#!/usr/bin/env python3
"""The installer's own tests that need no disc, no key, no display and no Windows: run by the release pipeline's
`checks` job on every push, and by a developer (python3 installer/tests/selftest.py [--work DIR]).

  1. swv-install builds (static) and answers --help, --version, --status, --check-key (wrong and malformed key: the
     codes bad-key, from stdin), --remove-version on an installation made of placeholder files, refuses to run
     without its payload
  2. the deflate decoder of the Windows setup program (installer/win/inflate.h) decodes what Python's zlib makes,
     at every level, stored blocks included, and rejects damaged streams
  3. the setup program's package format: package.py's build_sfx / unpack_sfx round trip
  4. installer/placeholder_assets.py writes zero includes of the configured sizes from a small fake decomp, and
     refuses to overwrite real ones
  5. the GUI and the undub builder load (their modules import; swv_undub.py --help)
  6. platform/include/swv/u8path.h, the game's UTF-8 file-name helpers (u8path_test.cpp)
Exit code 0 when all pass. Standard library only, plus clang (or cc).
"""
import argparse
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
INST = HERE.parent
FAILED = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILED.append(what)


def cc():
    return shutil.which("clang") or shutil.which("cc")


def engine_tests(work):
    exe = work / "swv-install"
    src = [INST / "src" / f for f in ("swv_install.c", "disc.c", "crypto.c", "plat.c")]
    r = subprocess.run([cc(), "-O1", "-Wall", "-o", str(exe), *map(str, src)], capture_output=True, text=True)
    check(r.returncode == 0, "swv-install compiles" + ("" if r.returncode == 0 else ":\n" + r.stderr[-2000:]))
    if r.returncode:
        return
    out = subprocess.run([str(exe), "--help"], capture_output=True, text=True).stdout
    check("--ps2-disc" in out and "--porcelain" in out, "--help lists the options")
    r = subprocess.run([str(exe), "--porcelain", "--payload", str(work / "nopayload"), "--status", str(work)], capture_output=True, text=True)
    check(r.returncode == 1 and '"code":"usage"' in r.stdout and "payload folder is missing" in r.stdout, "no payload: error, code usage")
    # a payload with a manifest only
    pay = work / "payload"
    pay.mkdir(exist_ok=True)
    (pay / "manifest.txt").write_text("target=test\nversion=selftest\nrelease=9.9.9\nexe_name=game\ngame_out=game\n")
    r = subprocess.run([str(exe), "--payload", str(pay), "--version"], capture_output=True, text=True)
    check(r.returncode == 0 and "9.9.9" in r.stdout, "--version prints the release")
    for key, what in (("00112233445566778899aabbccddeeff", "wrong key"), ("zzzz-qq-not-hex", "malformed key")):
        r = subprocess.run([str(exe), "--payload", str(pay), "--porcelain", "--check-key", "--common-key-stdin"],
                           input=key + "\n", capture_output=True, text=True)
        ev = [json.loads(line) for line in r.stdout.splitlines() if line.startswith("{")]
        err = [e for e in ev if e["t"] == "error"]
        check(r.returncode == 1 and err and err[0]["code"] == "bad-key" and key not in r.stdout, f"--check-key, {what}: bad-key, not echoed")
    # an installation of placeholder files: --status, --remove-version
    dest = work / "inst"
    (dest / "data/files/DISK1").mkdir(parents=True, exist_ok=True)
    over = dest / "data/undub-files"
    (over / "DISK1").mkdir(parents=True, exist_ok=True)
    (over / "DISK1/a.bin").write_bytes(b"x" * 10)
    (over / "swv-overlay.txt").write_text("version=undub\nbase=us\nF 10 DISK1/a.bin\ncomplete=1\n")
    (dest / "sakurawars5.ini").write_text(f"data={dest / 'data/files'}\ndata_version=us\noverlay={over}\ngame_version=undub\nvolume_music=80\n")
    r = subprocess.run([str(exe), "--payload", str(pay), "--porcelain", "--status", str(dest)], capture_output=True, text=True)
    st = next((json.loads(line) for line in r.stdout.splitlines() if '"t":"status"' in line), {})
    check(st.get("installation") and st.get("overlay_complete") and st.get("overlay_files") == 1, "--status reads an installation and its overlay")
    r = subprocess.run([str(exe), "--payload", str(pay), "--remove-version", "--dest", str(dest)], capture_output=True, text=True)
    ini = (dest / "sakurawars5.ini").read_text()
    check(r.returncode == 0 and not over.exists() and "overlay=" not in ini and "game_version" not in ini and "volume_music=80" in ini,
          "--remove-version deletes the overlay and its ini lines, keeps the rest")


def inflate_tests(work):
    t = work / "inflate_test.c"
    t.write_text('#include "inflate.h"\n#include <stdio.h>\n#include <stdlib.h>\n'
                 'int main(int c, char** v) { FILE* f = fopen(v[1], "rb"); fseek(f, 0, 2); long n = ftell(f); fseek(f, 0, 0);\n'
                 '  unsigned char* in = malloc(n + 1); fread(in, 1, n, f); fclose(f); size_t out = strtoul(v[2], 0, 10);\n'
                 '  unsigned char* o = malloc(out + 1); int r = inflate_raw(in, n, o, out); if (r) return 3;\n'
                 '  f = fopen(v[3], "wb"); fwrite(o, 1, out, f); fclose(f); return 0; }\n')
    exe = work / "inflate_test"
    r = subprocess.run([cc(), "-O2", "-Wall", "-I", str(INST / "win"), "-o", str(exe), str(t)], capture_output=True, text=True)
    check(r.returncode == 0, "inflate.h compiles on its own" + ("" if r.returncode == 0 else ":\n" + r.stderr[-2000:]))
    if r.returncode:
        return
    rnd = random.Random(5)
    samples = [b"", b"a", bytes(range(256)) * 300, os.urandom(70000), (INST / "package.py").read_bytes() * 3,
               bytes(rnd.choice(b"ab") for _ in range(200000))]
    good = True
    for i, data in enumerate(samples):
        for level in (0, 1, 6, 9):
            c = zlib.compressobj(level, zlib.DEFLATED, -15)
            comp = c.compress(data) + c.flush()
            (work / "in.bin").write_bytes(comp)
            r = subprocess.run([str(exe), str(work / "in.bin"), str(len(data)), str(work / "out.bin")])
            if r.returncode != 0 or (work / "out.bin").read_bytes() != data:
                good = False
                print(f"     sample {i} level {level}: rc {r.returncode}")
    check(good, "inflate.h decodes zlib's raw deflate at levels 0/1/6/9 (stored, fixed, dynamic blocks)")
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    comp = bytearray(c.compress(samples[4]) + c.flush())
    comp[len(comp) // 2] ^= 0xFF
    (work / "in.bin").write_bytes(bytes(comp))
    r = subprocess.run([str(exe), str(work / "in.bin"), str(len(samples[4])), str(work / "out.bin")])
    check(r.returncode != 0 or (work / "out.bin").read_bytes() != samples[4], "a damaged stream is not taken for the original")


def sfx_tests(work):
    sys.path.insert(0, str(INST))
    import package
    tree = work / "tree"
    (tree / "a/b").mkdir(parents=True, exist_ok=True)
    (tree / "a/b/x.txt").write_text("hello " * 1000)
    (tree / "noncompressible.bin").write_bytes(os.urandom(5000))
    (tree / "ü name.txt").write_text("utf-8 names")
    launcher = work / "launcher.bin"
    launcher.write_bytes(b"MZ" + b"\0" * 1000)
    exe = work / "test.exe"
    n, total = package.build_sfx(launcher, tree, exe)
    out = work / "unpacked"
    package.unpack_sfx(exe, out)
    same = all((out / p.relative_to(tree)).read_bytes() == p.read_bytes() for p in tree.rglob("*") if p.is_file())
    check(n == 3 and same, "setup program format: build_sfx / unpack_sfx round trip (stored and deflated files, UTF-8 names)")


def placeholder_tests(work):
    d = work / "decomp"
    (d / "config/SAKENS").mkdir(parents=True, exist_ok=True)
    (d / "config/SAKENS/config.yml").write_text("extract:\n- symbol: lbl_1\n  binary: assets/a.tpl\n  header: assets/a.inc\n")
    (d / "config/SAKENS/symbols.txt").write_text("lbl_1 = .data:0x80001000; // type:object size:0x23\n")
    r = subprocess.run([sys.executable, str(INST / "placeholder_assets.py"), str(d)], capture_output=True, text=True)
    inc = d / "build/SAKENS/include/assets/a.inc"
    ok = r.returncode == 0 and inc.read_text().count("0x00,") == 0x23 and (inc.parent / "PLACEHOLDER.txt").is_file()
    check(ok, "placeholder_assets.py writes zeros of the configured size")
    (inc.parent / "PLACEHOLDER.txt").unlink()
    r = subprocess.run([sys.executable, str(INST / "placeholder_assets.py"), str(d)], capture_output=True, text=True)
    check(r.returncode != 0, "placeholder_assets.py does not overwrite real asset includes")


def u8path_tests(work):
    """platform/include/swv/u8path.h: UTF-8 file names, non-ASCII folders, paths beyond 260 characters, the
    environment (the Windows build of the same test runs under Wine: docs/bringup.md, "Session 25 — paths")."""
    cxx = shutil.which("clang++") or shutil.which("c++")
    if not cxx:
        check(False, "u8path.h: no C++ compiler (clang++ or c++)")
        return
    exe = work / "u8path_test"
    r = subprocess.run([cxx, "-std=c++17", "-O1", "-Wall", "-I", str(INST.parent / "platform" / "include"), "-o", str(exe),
                        str(HERE / "u8path_test.cpp")], capture_output=True, text=True)
    check(r.returncode == 0, "u8path_test.cpp compiles" + ("" if r.returncode == 0 else ":\n" + r.stderr[-2000:]))
    if r.returncode:
        return
    d = work / "u8path"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir()
    value = "C:\\Users\\J\u00f6rg\u685c\\AppData"   # the test's kEnvValue
    r = subprocess.run([str(exe), str(d), "SWV_U8PATH_TEST"], capture_output=True, text=True,
                       env=dict(os.environ, SWV_U8PATH_TEST=value))
    check(r.returncode == 0, "u8path.h: non-ASCII names, rename, remove, a path beyond 260 characters, env"
          + ("" if r.returncode == 0 else ":\n" + r.stdout[-2000:] + r.stderr[-1000:]))
    shutil.rmtree(d, ignore_errors=True)


def module_tests():
    r = subprocess.run([sys.executable, "-I", str(INST / "undub/swv_undub.py"), "--help"], capture_output=True, text=True)
    check(r.returncode == 0 and "--ps2-disc" in r.stdout, "swv_undub.py --help")
    code = ("import sys; sys.path.insert(0, %r); import swv_engine; "
            "import importlib.util as u; s = u.spec_from_file_location('g', %r); "
            "assert s is not None" % (str(INST / "gui"), str(INST / "gui/swv_install_gui.py")))
    r = subprocess.run([sys.executable, "-c", code], capture_output=True, text=True)
    check(r.returncode == 0, "the GUI's engine module imports" + ("" if r.returncode == 0 else ": " + r.stderr[-500:]))
    r = subprocess.run([sys.executable, "-m", "py_compile", str(INST / "gui/swv_install_gui.py")], capture_output=True, text=True)
    check(r.returncode == 0, "the GUI compiles")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", type=Path)
    a = ap.parse_args()
    work = a.work or Path(tempfile.mkdtemp(prefix="swv-selftest-"))
    work.mkdir(parents=True, exist_ok=True)
    try:
        engine_tests(work)
        inflate_tests(work)
        sfx_tests(work)
        placeholder_tests(work)
        u8path_tests(work)
        module_tests()
    finally:
        if not a.work:
            shutil.rmtree(work, ignore_errors=True)
    print(f"\nselftest: {len(FAILED)} failed" if FAILED else "\nselftest: all passed")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
