#!/usr/bin/env python3
"""Builds the release artifact: an installer that contains no game code and no game data (docs/installer.md).

    installer/package.py linux   [--build build-release-linux]   [--work DIR] [--out dist] [--shared-libstdcxx]
    installer/package.py windows [--build build-release-windows] [--work DIR] [--out dist] --llvm-win DIR
    ... --downloads DIR        (installer/fetch_deps.py's folder: Python, LLVM, AppImage tools, by SHA-256)
    ... [--release VERSION] [--no-zip | --tarball] [--undub-repo DIR] [--undub-commit REV]
    ... [--reuse-payload STAGED-TREE]   (developer: only the installer programs, the GUI and the Python are new)

It does not configure or build aurora / Dawn: it reuses the archives of an existing build directory of the
port (BUILD; a release is packaged from the directories tools/build_release.sh makes) and takes the compile and link commands from that directory's compile_commands.json and
build.ninja. What it does itself:

  1. compiles swv-install (installer/src) for the target;
  2. recompiles the port's own translation units (platform/*, src/main) without debug information, with the
     developer's paths mapped away and with no default data root;
  3. stages the game sources the build needs (payload/src): the decomp's game TUs, the headers they include
     (dependency closure, found with the preprocessor), the TUs rewritten by tools/pc_xform.py and the thunks
     of tools/ldscript_aliases.py, the port's compat headers;
  4. compiles the game once as a reference (never shipped) to learn which symbols cross the game/platform
     boundary, and to prove that what is staged builds and links;
  5. links the platform part: Linux, two relocatable objects (ld -r); Windows, sakurawars5.exe exporting what
     the game needs + its import library;
  6. stages the GUI (installer/gui, docs/installer.md section 7): the wizard, its own Python with Tcl/Tk
     (python-build-standalone, --python-archive: the archive is checked against the SHA-256 pinned below), the
     launcher (install-gui in the AppImage; on Windows the setup program starts it), and the undub builder
     (installer/undub/swv_undub.py + the undub patcher's lib/recipe/patches from a pinned commit of the undub
     repository, --undub-repo / --undub-commit, recorded in payload/undub/VERSION.txt);
  7. writes the payload lists, documentation and licences, checks that no game code, data or art and no Wii
     common key and no home directory / user name of the packaging machine is in the output (the key is never in the repository either: the user supplies it to
     swv-install; installer/keyscan.py), and makes dist/SakuraWarsV-setup-VERSION-x86_64.AppImage or
     dist/SakuraWarsV-setup-VERSION-windows-x64.exe (one program: installer/win/setup_launcher.c + the folder),
     unpacks the result again and runs the same checks on it; dist/SHA256SUMS.

The reference build needs the asset includes dtk extracted for the decomp (DECOMP/build/SAKENS/include); they
are read at packaging time only and never copied. Without a disc, installer/placeholder_assets.py writes zeros of
the same names and sizes (docs/release.md, "No disc"): then assets_sha1 is the constant ASSETS_SHA1 and the
recorded object hash leaves out the units that include them (objects_sha256_skip), as it always does.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import keyscan  # noqa: E402
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import pso_list  # noqa: E402  (tools/pso_list.py: the pipeline pre-warm list, text -> initial_pipeline_cache.db)
import pins  # noqa: E402  (installer/pins.py: every file and commit a release is built from, with its SHA-256)  (installer/keyscan.py: the scan that proves the Wii common key is not in what ships)

PORT = Path(__file__).resolve().parent.parent
INST = PORT / "installer"
DOL_SHA1 = "bcac2ab28662d7cb7460a520d5e90cf8e5d4aa60"
RETAIL_LIST_SHA1 = "204159b397f92ccaa93fa653711b5af590246007"  # swv-install --check-disc on the retail image
DOL_SIZE = 4440800
UNDUB_DOL_SHA1 = "5fd99ac89aaa6251d393436af581bdc585397eab"  # sakura-wars-v-wii-undub dolpatch.py applied to the retail dol
# SHA-1 over the byte ranges of the retail main.dol that the asset includes hold (assets.txt order). A hash of the
# player's data, not the data: it lets swv-install accept a modified dol whose build inputs are the original bytes.
# Kept here so that a package can be made without the dol (installer/placeholder_assets.py); with real includes it
# is computed and must equal this.
ASSETS_SHA1 = "b25a631233cf3ccbbd83c81e8d6f74d99d54c329"
# SHA-256 of the first 16 bytes of the envelope attack table of nw4r's sound library in main.dol (0x803D5410, one of
# the asset includes; platform/compat/src/swv_snd_tables.c), as the dol stores it (big-endian floats) and as an x86
# program would (little-endian). Only the game objects built on the player's machine may hold the table; the scan of
# check_no_common_key looks for these windows in everything that ships, in binary and as text. Hashes, not the data.
SND_TABLE_SHA256_16 = {"big-endian": "818ebd5c419736da068a1803a9d084188a6c9b5fa08fc3d8cfc1c886fc40d8e8",
                       "little-endian": "ef526c4c3f3986a7216e22ee3a27f7eeb49917fba18053acd26540a517186637"}
GAME_TARGET = "swv_game"
# The Python the GUI runs with: python-build-standalone (https://github.com/astral-sh/python-build-standalone),
# CPython with Tcl/Tk linked in (Linux) or beside it (Windows), relocatable, needs nothing of the system's. One
# release, named by its date; the SHA-256 are those of the release's SHA256SUMS. --python-archive gives the file,
# downloaded beforehand (package.py does not download anything).
# (the files and their SHA-256: installer/pins.py)
PBS_RELEASE = pins.PBS_RELEASE
PBS_URL = f"https://github.com/astral-sh/python-build-standalone/releases/download/{PBS_RELEASE}/"
PYTHON_ARCHIVES = {t: (pins.FILES[f"python-{t}"][0], pins.FILES[f"python-{t}"][2]) for t in ("linux", "windows")}
# The licences of what is linked into that Python, from the project's repository at the release's tag and Tk's own:
# --python-licences DIR has them (installer/fetch_deps.py puts them into DOWNLOADS/pbs-licences).
PBS_LICENCES = {v[0]: v[2] for k, v in pins.FILES.items() if k.startswith("pbs-licence:")}
# what each Python has linked in (Windows: the DLLs beside python.exe; Tk 8.6's licence is in its own folder there)
PBS_LICENCES_FOR = {
    "linux": list(PBS_LICENCES),
    "windows": ["LICENSE.bzip2.txt", "LICENSE.expat.txt", "LICENSE.libffi.txt", "LICENSE.liblzma.txt", "LICENSE.mpdecimal.txt",
                "LICENSE.openssl-3.txt", "LICENSE.sqlite.txt", "LICENSE.tcl.txt", "LICENSE.tix.txt", "LICENSE.zlib.txt"],
}
# of the Python: what an installer has no use for (in its library; and beside it)
PY_UNUSED = ("site-packages", "ensurepip", "idlelib", "turtledemo", "test", "lib2to3", "pydoc_data", "venv",
             "tkinter/test", "sqlite3/test", "ctypes/test", "distutils/tests")
PY_UNUSED_BESIDE = {"linux": ("include", "share", "lib/pkgconfig", "lib/itcl*", "lib/thread*", "lib/libpython3*",
                              "lib/tk*/demos", "lib/tk*/images", "lib/tcl*/tcltest*"),
                    "windows": ("include", "libs", "Scripts", "tcl/tk*/demos", "tcl/tk*/images", "tcl/tcl*/tcltest*",
                                "DLLs/_test*.pyd", "DLLs/_ctypes_test.pyd", "DLLs/xxlimited*.pyd", "DLLs/_msi.pyd")}
# the undub patcher's files the undub builder uses (payload/undub/patcher)
UNDUB_PATCHER = ("patcher/lib/rofs.py", "patcher/lib/sfc.py", "patcher/lib/sfd.py", "patcher/lib/afs.py", "patcher/lib/vcdiff.py",
                 "patcher/recipe.json", "patcher/patches", "LICENSE")
OUR_TARGETS = ("sakurawars5", "swv_gfx", "swv_snd", "swv_cri", "swv_rvl", "swv_rvl_mem", "swv_rvl_layout")


def log(msg):
    print(f"package: {msg}", flush=True)


def die(msg):
    sys.exit(f"package: ERROR: {msg}")


def run(cmd, cwd=None, check=True, capture=False, env=None):
    r = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=subprocess.PIPE if capture else None,
                       stderr=subprocess.STDOUT if capture else None, text=True, env=env)
    if check and r.returncode != 0:
        if capture:
            print(r.stdout[-6000:])
        die(f"command failed ({r.returncode}): {' '.join(str(c) for c in cmd)[:400]}")
    return r


def parallel(jobs, fn, what):
    t0 = time.time()
    failed = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        for job, (rc, out) in zip(jobs, ex.map(fn, jobs)):
            if rc != 0:
                failed.append((job, out))
    if failed:
        for job, out in failed[:3]:
            print(out[-3000:])
        die(f"{what}: {len(failed)} of {len(jobs)} failed")
    log(f"{what}: {len(jobs)} in {time.time() - t0:.0f} s")


def nm(paths, flags=()):
    """[(file-or-member, type, name)] for the given objects / archives"""
    out = []
    paths = [str(p) for p in paths]
    for i in range(0, len(paths), 200):
        r = subprocess.run(["llvm-nm", "-A", *flags, *paths[i:i + 200]], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        for line in r.stdout.splitlines():
            parts = line.rsplit(None, 2)
            if len(parts) == 3 and len(parts[1]) == 1:
                out.append((parts[0], parts[1], parts[2]))
            elif len(parts) == 2 and len(parts[1]) > 0:  # "file: U name" splits into 3; "file:         U name" too
                pass
    return out


def defined_undefined(paths):
    defined, undefined, types = set(), set(), {}
    for _f, t, name in nm(paths):
        if t in "Uw":
            undefined.add(name)
        elif t.isupper() and t != "N":  # global definitions only (local labels are not link names)
            defined.add(name)
            types[name] = t
    return defined, undefined - defined, types


# ---------------------------------------------------------------------------------------------------------
class Build:
    """An existing build directory of the port: compile commands and the executable's link line."""

    def __init__(self, path, windows):
        self.dir = Path(path).resolve()
        self.windows = windows
        cc = self.dir / "compile_commands.json"
        if not cc.exists():
            die(f"{cc} not found: {self.dir} is not a configured build directory of the port")
        self.entries = json.loads(cc.read_text())
        for e in self.entries:
            e["args"] = shlex.split(e["command"])
            e["out"] = self._output(e["args"])
        self.decomp = None
        for e in self.entries:
            m = re.search(r"(/[^\"]*?)/src/auto/text_", e["file"])
            if m:
                self.decomp = Path(os.path.realpath(m.group(1)))
                break
        if not self.decomp:
            die("no game TU in compile_commands.json (was the build configured with SWV_WITH_GAME=OFF?)")

    def _output(self, args):
        for i, a in enumerate(args):
            if a == "-o":
                return args[i + 1]
            if a.startswith("/Fo"):
                return a[3:]
        return ""

    def target(self, name):
        return [e for e in self.entries if f"CMakeFiles/{name}.dir/" in e["out"]]

    def link_line(self):
        """(objects, flags+libraries tokens) of the sakurawars5 link in build.ninja"""
        text = (self.dir / "build.ninja").read_text()
        exe = "sakurawars5.exe" if self.windows else "sakurawars5"
        m = re.search(rf"^build {re.escape(exe)}: \S+ (.*?)(?: \|.*)?$\n((?:  .*\n)+)", text, re.M)
        if not m:
            die("sakurawars5 link statement not found in build.ninja")
        objs = shlex.split(m.group(1).split(" | ")[0].split(" || ")[0])
        vars_ = dict(re.findall(r"^  (\w+) = (.*)$", m.group(2), re.M))
        return objs, shlex.split(vars_.get("LINK_FLAGS", "")), shlex.split(vars_.get("LINK_LIBRARIES", ""))


def strip_compile_args(args, windows):
    """the flags of a compile command without compiler, input, output, include dirs and debug info"""
    out, skip = [], 0
    for i, a in enumerate(args[1:], 1):
        if skip:
            skip -= 1
            continue
        if a in ("-o", "-MF", "-MT", "-MQ") and not windows:
            skip = 1
            continue
        if a == "-MT" and windows:  # static CRT selection (clang-cl)
            out.append(a)
            continue
        if a in ("-c", "--", "-g", "-MD", "/nologo") or a.startswith(("/Fo", "/Fd", "/imsvc", "/showIncludes")):
            continue
        if a == "-I" or a == "-include":
            skip = 1
            continue
        if a.startswith(("-I", "/FI", "-include")):
            continue
        # the path maps of a release build (cmake/release.cmake) name the build machine; the user's compile runs
        # on relative paths inside the payload and needs none
        if a.startswith(("-ffile-prefix-map=", "/clang:-ffile-prefix-map=", "-fmacro-prefix-map=", "-fdebug-prefix-map=")):
            continue
        if i == len(args) - 1:  # the source file
            continue
        out.append(a)
    return out


# ---------------------------------------------------------------------------------------------------------
def build_installer(target, work, stage, xwin):
    srcs = [INST / "src" / f for f in ("swv_install.c", "disc.c", "crypto.c", "plat.c")]
    if target == "linux":
        out = stage / "swv-install"
        run(["clang", "-O2", "-Wall", "-Wextra", "-static", "-s", f"-ffile-prefix-map={PORT}=.", "-o", out, *srcs])
    else:
        out = stage / "swv-install.exe"
        inc = [f"/imsvc{xwin}/crt/include", f"/imsvc{xwin}/sdk/include/ucrt", f"/imsvc{xwin}/sdk/include/um", f"/imsvc{xwin}/sdk/include/shared"]
        lib = [f"/libpath:{xwin}/crt/lib/x86", f"/libpath:{xwin}/sdk/lib/um/x86", f"/libpath:{xwin}/sdk/lib/ucrt/x86"]
        objdir = work / "installer-obj"
        objdir.mkdir(parents=True, exist_ok=True)
        run(["clang-cl", "--target=i686-pc-windows-msvc", "/nologo", "/O2", "/MT", "/W3", "/D_CRT_SECURE_NO_WARNINGS", "/DUNICODE", "/D_UNICODE",
             f"/clang:-ffile-prefix-map={PORT}=.", *inc, f"/Fo{objdir}/", "/c", *srcs])
        res = win_resource(work, "swv-install", "Sakura Wars V PC port: installer (command line)", "swv-install.exe")
        run(["lld-link", "/nologo", f"/out:{out}", "/subsystem:console", "/machine:x86", "/manifest:no", *lib, *sorted(objdir.glob("*.obj")), res,
             "kernel32.lib", "user32.lib", "shell32.lib", "ole32.lib", "comdlg32.lib", "uuid.lib"])
    log(f"installer program: {out.name} ({out.stat().st_size // 1024} kB)")
    return out


def recompile_ours(b, work, extra_flags, imports_header=None, tag="our"):
    """Recompiles the port's own TUs with the build directory's flags, minus debug info, plus path mapping.
    Returns {original object path (relative to the build dir): new object path}."""
    outdir = work / f"{tag}-obj"
    if outdir.exists():
        shutil.rmtree(outdir)
    jobs, mapping = [], {}
    maps = [f"-ffile-prefix-map={PORT}=.", f"-ffile-prefix-map={b.decomp}=decomp", f"-ffile-prefix-map={b.dir}=build",
            f"-ffile-prefix-map={os.path.realpath(PORT)}=."]
    for t in OUR_TARGETS:
        for e in b.target(t):
            new = outdir / e["out"]
            new.parent.mkdir(parents=True, exist_ok=True)
            args = []
            skip = 0
            src = e["args"][-1]
            for i, a in enumerate(e["args"]):
                if skip:
                    skip -= 1
                    continue
                if a == "-o":
                    args += ["-o", str(new)]
                    skip = 1
                elif a.startswith("/Fo"):
                    args.append(f"/Fo{new}")
                elif a == "-g" or a.startswith("/Fd"):
                    continue
                elif a.startswith("-DSWV_DEFAULT_DATA_ROOT="):
                    args.append('-DSWV_DEFAULT_DATA_ROOT=""')
                else:
                    args.append(a)
            ins = [(f"/clang:{m}" if b.windows else m) for m in maps] + list(extra_flags)
            if imports_header:
                ins.append(f"/FI{imports_header}")
            # insert before the "-c" / "--" tail so that the source stays last
            cut = args.index("-c")
            args = args[:cut] + ins + args[cut:]
            jobs.append((args, e["directory"], src))
            mapping[e["out"]] = new

    def one(job):
        r = subprocess.run(job[0], cwd=job[1], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, f"{job[2]}:\n{r.stdout}"

    parallel(jobs, one, f"recompiled the port's own TUs ({tag})")
    return mapping


def rebuild_archives(b, mapping, objs, libs, work, tag="our"):
    """Replaces, in the link inputs, our objects and our archives by the recompiled ones."""
    ar = "llvm-lib" if b.windows else "llvm-ar"
    new_objs = [str(mapping.get(o, b.dir / o)) for o in objs]
    for o in objs:
        if o not in mapping:
            die(f"link input {o} is not one of the recompiled objects")
    by_base = {}
    for orig, new in mapping.items():
        by_base.setdefault(os.path.basename(orig), []).append((orig, new))
    new_libs = []
    libdir = work / f"{tag}-lib"
    libdir.mkdir(parents=True, exist_ok=True)
    for tok in libs:
        p = b.dir / tok
        is_ours = re.fullmatch(r"platform/(gfx|snd|cri|rvl)/(lib)?swv_\w+\.(a|lib)", tok)
        if not is_ours:
            new_libs.append(str(p) if (tok.endswith((".a", ".lib")) and p.exists()) else tok)
            continue
        members = subprocess.run(["llvm-ar", "t", str(p)], stdout=subprocess.PIPE, text=True, check=True).stdout.split()
        tdir = re.sub(r"^(lib)?(swv_\w+)\.(a|lib)$", r"\2", os.path.basename(tok))
        new_members = []
        for mname in members:
            base = os.path.basename(mname)
            cands = [n for o, n in by_base.get(base, []) if f"/{tdir}" in o or f"{tdir}_" in o]
            if len(cands) != 1:
                cands = [n for o, n in by_base.get(base, []) if o.endswith(mname)] or cands
            if len(cands) != 1:
                die(f"{tok}: member {mname} has {len(cands)} recompiled candidates")
            new_members.append(str(cands[0]))
        out = libdir / os.path.basename(tok)
        if out.exists():
            out.unlink()
        if b.windows:
            run(["llvm-lib", "/nologo", f"/out:{out}", *new_members])
        else:
            run(["llvm-ar", "rcs", out, *new_members])
        new_libs.append(str(out))
    return new_objs, new_libs


# ---------------------------------------------------------------------------------------------------------
def stage_sources(b, payload, work, windows):
    """payload/src and the TU list. Returns [(lang, relpath)]."""
    src = payload / "src"
    decomp = b.decomp
    game = b.target(GAME_TARGET)
    gen_marker = "/swv_game_gen/"
    # 1. everything that may be needed (pruned to the dependency closure below)
    for sub in ("src/auto", "src/auto_data", "src/Izumi", "include"):
        shutil.copytree(decomp / sub, src / "decomp" / sub)
    shutil.copytree(PORT / "platform/compat", src / "compat")
    # 2. generated sources: pc_xform.py rewrites, ldscript thunks (inputs: decomp sources only)
    (src / "gen").mkdir()
    tus = []
    xform = PORT / "tools/pc_xform.py"
    jobs = []
    for e in game:
        f = os.path.realpath(e["file"])
        cxx = "-TP" in e["args"] or f.endswith((".cpp", ".cc")) or "-std=gnu++17" in e["args"] or "-std:c++17" in e["args"]
        if gen_marker in f:
            rel = f.split(gen_marker, 1)[1]
            if rel == "swv_cxx_thunks.c":
                out = src / "gen" / rel
                run([sys.executable, PORT / "tools/ldscript_aliases.py", decomp, out, "--version", "SAKENS", "--report", work / "ldscript_aliases.txt"], capture=True)
            else:
                out = src / "gen" / rel
                out.parent.mkdir(parents=True, exist_ok=True)
                orig = decomp / "src" / (rel[:-2] if rel.endswith(".cpp") and not (decomp / "src" / rel).exists() else rel)
                if not orig.exists():
                    die(f"cannot find the decomp source of generated TU {rel}")
                flag = ["--cxx"] if str(orig) != str(decomp / "src" / rel) else []
                jobs.append([sys.executable, str(xform), str(orig), str(out), *flag])
            tus.append(("cxx" if cxx else "c", f"src/gen/{rel}"))
        elif f.startswith(str(decomp) + "/"):
            tus.append(("cxx" if cxx else "c", "src/decomp/" + os.path.relpath(f, decomp)))
        elif "/platform/compat/" in f:
            tus.append(("cxx" if cxx else "c", "src/compat/" + f.split("/platform/compat/", 1)[1]))
        else:
            die(f"game TU from an unexpected place: {f}")

    def one(cmd):
        r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, r.stdout

    parallel(jobs, one, "pc_xform")
    # pc_xform.py writes `#line 1 "<absolute path of the decomp source>"`: name the staged copy instead, so that no
    # path of the packaging machine is in the shipped sources (the path is relative to payload/, where the installer
    # runs the compiler)
    for cmd in jobs:
        out = Path(cmd[3])
        text = out.read_text(errors="surrogateescape")
        fixed = text.replace(f'"{decomp}/', '"src/decomp/')
        if fixed != text:
            out.write_text(fixed, errors="surrogateescape")
    return tus


def game_flags(b, windows):
    game = b.target(GAME_TARGET)
    c = [e for e in game if e["file"].endswith(".c") and "-TP" not in e["args"]]
    cxx = [e for e in game if e not in c]
    res = []
    for group, name in ((c, "C"), (cxx, "C++")):
        flagsets = {tuple(strip_compile_args(e["args"], windows)) for e in group}
        if len(flagsets) != 1:
            die(f"the {name} game TUs do not all have the same flags ({len(flagsets)} variants)")
        res.append(list(flagsets.pop()))
    return res


def write_rsp(path, args):
    with open(path, "w", newline="\n") as f:
        for a in args:
            if re.search(r'[\s"\\]', a):
                a = '"' + a.replace("\\", "\\\\").replace('"', '\\"') + '"'
            f.write(a + "\n")


def compile_game(payload, tus, cc_cmd, windows, objdir, assets_inc, extra=(), deps=False):
    objdir.mkdir(parents=True, exist_ok=True)
    jobs = []
    for i, (lang, rel) in enumerate(tus):
        obj = objdir / f"{i:04d}_{os.path.basename(rel)}{'.obj' if windows else '.o'}"
        rsp = "@cflags_cxx.rsp" if lang == "cxx" else "@cflags_c.rsp"
        if windows:
            cmd = [*cc_cmd, rsp, f"-I{assets_inc}", *extra, f"/Fo{obj}", "-c", "--", rel]
        else:
            cmd = [*cc_cmd, rsp, f"-I{assets_inc}", *extra, "-o", str(obj), "-c", rel]
            if deps:
                cmd += ["-MD", "-MF", str(obj) + ".d"]
        jobs.append((cmd, obj))

    def one(job):
        r = subprocess.run(job[0], cwd=payload, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return r.returncode, " ".join(job[0][-3:]) + "\n" + r.stdout

    parallel(jobs, one, "reference compile of the game")
    return [j[1] for j in jobs]


def prune_sources(payload, tus, cc_cmd, windows, assets_inc, work):
    """Keeps only the files under payload/src that the preprocessor reads for some TU."""
    depdir = work / "deps"
    if depdir.exists():
        shutil.rmtree(depdir)
    depdir.mkdir(parents=True)
    jobs = []
    for i, (lang, rel) in enumerate(tus):
        rsp = "@cflags_cxx.rsp" if lang == "cxx" else "@cflags_c.rsp"
        d = depdir / f"{i:04d}.d"
        if windows:
            # the GNU-style dependency file through the clang-cl driver
            cmd = [*cc_cmd, rsp, f"-I{assets_inc}", "/clang:-MM", f"/clang:-MF{d}", "/clang:-MG", "/Zs", "--", rel]
        else:
            cmd = [*cc_cmd, rsp, f"-I{assets_inc}", "-MM", "-MF", str(d), "-fsyntax-only", rel]
        jobs.append((cmd, d))

    def one(job):
        r = subprocess.run(job[0], cwd=payload, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        return (0 if job[1].exists() else r.returncode or 1), " ".join(job[0][-2:]) + "\n" + r.stdout

    parallel(jobs, one, "dependency scan")
    used = set()
    for _cmd, d in jobs:
        text = d.read_text().replace("\\\n", " ")
        text = text.split(":", 1)[1] if ":" in text else text
        for tok in shlex.split(text):
            p = os.path.normpath(os.path.join(payload, tok)) if not os.path.isabs(tok) else os.path.normpath(tok)
            used.add(p)
    removed = kept = 0
    src = payload / "src"
    for root, _dirs, files in os.walk(src, topdown=False):
        for f in files:
            p = os.path.join(root, f)
            if os.path.normpath(p) in used:
                kept += 1
            else:
                os.unlink(p)
                removed += 1
        if not os.listdir(root):
            os.rmdir(root)
    log(f"source snapshot: {kept} files kept (dependency closure), {removed} unused files dropped")
    outside = sorted(u for u in used if not u.startswith(str(payload)) and "/lib/clang/" not in u and not u.startswith(str(assets_inc)))
    if outside:
        die("game TUs read files outside the payload: " + ", ".join(outside[:10]))
    builtin = sorted({os.path.basename(u) for u in used if "/lib/clang/" in u})
    # the units that read an asset include (built from the player's dol): left out of the recorded object hash
    asset_tus = []
    for i, (_cmd, d) in enumerate(jobs):
        if str(assets_inc) in d.read_text():
            asset_tus.append(i)
    log(f"translation units that include the dol's asset data: {asset_tus}")
    return builtin, asset_tus


# ---------------------------------------------------------------------------------------------------------
README_INSTALLER = """Sakura Wars V: So Long, My Love -- PC port installer {release} ({target})
======================================================================

This is an unofficial fan-made PC port of the Wii game "Sakura Wars: So Long, My Love" (US release, game ID
SAKENS). It is not affiliated with or endorsed by SEGA, Red Entertainment, NIS America or Nintendo.
The installer contains NO game: no program code of the game in executable form, no graphics, no sound, no
text. It builds the game on your computer from YOUR OWN disc image.
Project page: https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port

What you need
-------------
  * your own dump of the US Wii disc as .wbfs, .iso or .ciso (RVZ/WIA/GCZ: convert to ISO with Dolphin first:
    right-click the game > Convert File... > Format: ISO)
  * about 6.5 GB of free disk space (10.6 GB if you install both game versions, see below)
  * the Wii common key (see "The Wii common key" below): it is NOT included, the installer asks for it
{needs}

How to install
--------------
{how}

    swv-install --disc PATH/TO/IMAGE --dest FOLDER

(The window runs exactly this program; its Summary page shows the command line for what you chose.)
The installer identifies the image (it must be the US release), extracts the game
data from it, compiles the game's program for your computer, links it and test-runs it for a few seconds
(the game's window may appear briefly).
{time}

The Wii common key
------------------
A Wii disc image is encrypted. To read it, every Wii disc tool needs the Wii "common key": 16 bytes (32 hex
digits) built into every Wii console. The key is NOT part of this package and the installer cannot supply or
download it: you provide it yourself (for example from a key dump of your own console). Any one of:

    swv-install ... --common-key 0123456789abcdef0123456789abcdef      (your 32 hex digits)
    swv-install ... --common-key-file PATH      (a file of exactly 16 bytes, or a text file with 32 hex digits)
    the environment variable WII_COMMON_KEY     (32 hex digits)
    a file common-key.bin (16 bytes) or common-key.txt (32 hex digits) in the folder of the installer program
    or type / paste it when the installer asks (what you type is not displayed); "b" there opens a file dialog

The installer checks what you give against a fingerprint of the key and says at once if it is not the right
key. The key is only used to read the image. It is not stored, not shown and not written to any log, so a
later run asks again unless you use one of the file or environment forms.

Run "swv-install --help" for the options. Running it again continues or repairs an installation.
To uninstall, delete the folder. Save games are kept elsewhere (README.txt in the installed folder).

Modified images are accepted as long as the game's program on the image is the original one. If a mod also
patched the program, the image is still accepted when the patch does not touch what the installer takes from
the program, but the patch itself is NOT part of the PC build: the game is built from the source of the
original program. The installer says what it found. Other regions' discs cannot be used.

The fan undub (sakura-wars-v-wii-undub: Japanese voices, the characters' original names, subtitled movies) is
supported: its one program patch, the movie subtitles, is built into the PC game and switches itself on when
the data has subtitle text. The first build of that undub image stores 42 data files with misplaced chunks
(they crash the Wii game at the start of every battle); the PC game repairs them when it reads them. The
corrected undub image needs no repair.

Two game versions in one installation
-------------------------------------
If you have both the image of the US disc and an undub image, you can install both and choose in the game:

    swv-install --disc US-IMAGE --undub-disc UNDUB-IMAGE --dest FOLDER

The first version's data is extracted completely (data/files); of the other image only the files whose
content differs are stored (about 4.1 GB: the voices, the movies, about 210 script, text and texture files),
in data/undub-files (or data/us-files). The installer finds them by comparing the two images file by file.
The order does not matter, and the second image can be added later: run the installer again with the other
image and the same --dest. An installation keeps the data it started with as its base.
In the game, open the PC settings (F1, or Minus on the game's Options screen) and set "Game version" to
"US Wii release" or "Undub"; the choice is used from the next start. The two versions are whole packages:
Japanese voices, original names and movie subtitles come together or not at all. Save games work with both.
With one image installed that setting shows the installed version and cannot be changed.

Making the undub from your PS2 discs
------------------------------------
Instead of an undub image, the undub can be made by the installer itself from your PS2 disc 2 "Japanese
Voice Over" (SLUS-21930, as an ISO) and the installed US files, with the undub patcher's own recipe (every file
is checked against the undub's reference; no other tool, no ISO, a few minutes):

    swv-install --disc US-IMAGE --ps2-disc PS2-DISC2.iso --dest FOLDER        (with a new installation)
    swv-install --dest FOLDER --ps2-disc PS2-DISC2.iso                        (added to an installation later:
                                                                               no Wii image and no key needed)

Add --jpn-disc JAPAN.iso (the Japanese PS2 release, SLPM-67009) for the Japanese sound track of the one late
movie (mv3320) that the US PS2 discs lack. In the window: the Undub page, "Make it from my discs".
Other changes to an installation: --status (what it has), --remove-version (delete the second version),
--start-version us|undub (which one the game starts with). Adding a version later does not rebuild the game.

Status: work in progress, expect bugs (README.txt in the installed folder says how far the game has been
tested).{status}

Problems: please report them at https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues, with
install.log from the installation folder (and sakurawars5.log, if the game itself misbehaves), your system
(Windows version or Linux distribution) and your GPU. Never attach the Wii common key or game files.

What is inside this package
---------------------------
  swv-install        the installer program
  payload/src        source code: a reconstruction (decompilation) of the game's program logic and the port's
                     compatibility headers; compiled on your machine
  payload/platform   the port's own platform code and the open-source libraries it uses (rendering, input,
                     audio, video decoding), prebuilt
{inside}  licences/          licences of the bundled open-source components
"""

README_GAME_HEAD = """Sakura Wars V: So Long, My Love -- PC port ({target})
======================================================================

This folder was built by the installer {release} (swv-install) from your own disc image.

  {exe}            the game (start this)
  sakurawars5.ini        settings; data= is the folder with the game data. The game's PC settings screen
                         (F1) writes its values here too
  data/files             the game data extracted from your disc
  data/undub-files       only if a second image was installed: the files of the other game version that
  (or data/us-files)     differ, and their list swv-overlay.txt
  install.log            what the installer did
  CONTROLS.md, OPTIONS.md, DEVIATIONS.md, licences/

If you move this folder, edit the data= line in sakurawars5.ini (or run the installer again with the new
--dest; it finds the data that is already there). To uninstall, delete the folder.
{extra}
"""


def game_readme(target):
    """The installed folder's README: the head above + the common sections of tools/package_common.sh."""
    plat = "windows" if target == "windows" else "linux"
    r = subprocess.run(["bash", "-c", f'. "{PORT}/tools/package_common.sh"; pkg_readme {plat}'], stdout=subprocess.PIPE, text=True, check=True)
    text = r.stdout
    # sections 1 and 2 (extracting the disc by hand, writing the ini) are what the installer did
    m = re.search(r"^3\. Starting\n", text, re.M)
    body = text[m.start():] if m else text
    body = re.sub(r"^(\d)\. ", lambda mm: f"{int(mm.group(1)) - 2}. ", body, flags=re.M)
    extra = ("\nDo not rename sakurawars5.exe: swvgame.dll (the game's program, built on your machine) is bound to that name.\n"
             if target == "windows" else "")
    head = README_GAME_HEAD.format(release=release_version_cached(), target="Windows, 32-bit x86" if target == "windows" else "Linux, 32-bit x86",
                                   exe="sakurawars5.exe" if target == "windows" else "sakurawars5    ", extra=extra)
    return head + "\n" + body


def stage_docs(stage, payload, target, b):
    docs = payload / "docs"
    docs.mkdir()
    lic = stage / "licences"
    lic.mkdir()
    shutil.copy(PORT / "docs/controls.md", docs / "CONTROLS.md")
    shutil.copy(PORT / "docs/options.md", docs / "OPTIONS.md")
    dev = "\n".join(l for l in (PORT / "docs/deviations/README.md").read_text().splitlines() if not l.startswith("!["))
    (docs / "DEVIATIONS.md").write_text(dev + "\n")
    text = game_readme(target)
    (docs / "README.txt").write_text(text.replace("\n", "\r\n") if target == "windows" else text)
    # licences of what is linked into the platform part
    found = []
    cands = [(PORT / "extern/aurora/LICENSE", "aurora")]
    for d in sorted((b.dir / "_deps").glob("*-src")):
        for name in ("LICENSE", "LICENSE.txt", "LICENSE.md", "COPYING", "LICENSE.TXT", "LICENSE.rst", "license.txt"):
            if (d / name).is_file():
                cands.append((d / name, d.name[:-4]))
                break
    for extra in ("third_party/abseil-cpp/LICENSE", "third_party/spirv-tools/src/LICENSE", "third_party/spirv-headers/src/LICENSE",
                  "third_party/vulkan-headers/src/LICENSE.md", "third_party/vulkan-utility-libraries/src/LICENSE.md"):
        p = b.dir / "_deps/dawn-src" / extra
        if p.is_file():
            cands.append((p, "dawn-" + extra.split("/")[1]))
    # the port's own code and documents (CC0 1.0) and the decompilation, whose sources are in payload/src
    if not (PORT / "LICENSE").is_file():
        die("the port's LICENSE file is missing")
    cands.insert(0, (PORT / "LICENSE", "SakuraWarsV-port"))
    cands.insert(1, (b.decomp / "LICENSE", "decompilation"))
    for p, name in cands:
        if p.is_file():
            shutil.copy(p, lic / f"LICENSE-{name}.txt")
            found.append(name)
    # vendored single-header libraries: no separate licence file, the notice is in the header
    plm = (PORT / "platform/cri/third_party/pl_mpeg/pl_mpeg.h").read_text(errors="replace")
    head = plm[plm.index("/*") + 2:plm.index("-- Synopsis")].strip()
    if "SPDX-License-Identifier: MIT" not in head:
        die("pl_mpeg.h: licence notice not found in the header")
    (lic / "LICENSE-pl_mpeg.txt").write_text(head + "\n\n(notice from the top of pl_mpeg.h, the version built into this port)\n")
    stb = (PORT / "platform/gfx/third_party/stb/stb_image_write.h").read_text(errors="replace")
    at = stb.rfind("This software is available under 2 licenses")
    if at < 0:
        die("stb_image_write.h: licence text not found in the header")
    (lic / "LICENSE-stb_image_write.txt").write_text(
        "stb_image_write (licence text from the end of stb_image_write.h)\n\n" + stb[at:stb.rindex("*/")].rstrip("-\n ") + "\n")
    found += ["pl_mpeg", "stb_image_write"]
    (lic / "README.txt").write_text(
        "Licences of this port and of the open-source components built into its platform part.\n"
        "The port's own code and documents: CC0 1.0 Universal (LICENSE-SakuraWarsV-port.txt).\n"
        "The game source reconstruction (payload/src/decomp): CC0 1.0 Universal (LICENSE-decompilation.txt).\n"
        "Vendored in the port: pl_mpeg (MIT), stb_image_write (public domain or MIT).\n"
        "Also used: SQLite (public domain).\n"
        "No game data and no compiled game code is part of this archive.\n")
    shutil.copytree(lic, docs / "licences")
    log("licences: " + ", ".join(found))


def readme_parts(windows):
    """(needs, how, inside) of the installer's README for a target"""
    if not windows:
        needs = ("  * clang, the 32-bit C/C++ link environment, and the 32-bit libraries the game uses (zlib, zstd, libpng,\n"
                 "    FreeType, the desktop's X11 or Wayland and sound libraries, a 32-bit Vulkan driver; SDL 3 is part of\n"
                 "    the game). The installer checks this first and prints the package names for Arch, Debian/Ubuntu and\n"
                 "    Fedora if something is missing.")
        how = ("The installer is one file, {linux_name}: a 64-bit Linux program that builds\n"
               "the 32-bit game. Make it executable (chmod +x, or the file manager's properties) and start it: without\n"
               "arguments a window leads through the steps (checks, disc image, undub, key, folder) and runs the\n"
               "installer. Without FUSE (some containers, very old systems) start it with --appimage-extract-and-run.\n"
               "The installed game does not need the AppImage afterwards. Check that the download is the real one: its\n"
               "SHA-256 must be the one published with the release (SHA256SUMS; sha256sum -c SHA256SUMS).\n\n"
               "With arguments it is the command line (\"./{linux_name} --help\"), for example:")
        inside = ("  install-gui        the installer's window (gui/; run with this computer's Python 3.8+ with tkinter\n"
                  "                     when it has one, else with the Python in python/)\n"
                  "  payload/runtime    initial_pipeline_cache.db: the render states the game compiles in the background\n"
                  "                     at start (copied next to the game; render settings only, no game data)\n"
                  "  python/            Python 3.12 with Tcl/Tk (python-build-standalone), used only by the installer\n"
                  "  payload/undub      makes the undub from your PS2 discs (with the undub patcher's code and recipe)\n"
                  "  (in the AppImage these are under opt/swv-installer; --appimage-extract unpacks it)\n")
    else:
        needs = ("  * 64-bit Windows 10 or 11 (the bundled compiler is a 64-bit program; the game itself is 32-bit)\n"
                 "  * a GPU with Vulkan, Direct3D 12 or Direct3D 11 drivers (the game uses Vulkan if it can, else Direct3D;\n"
                 "    PC Settings -> Display -> Graphics backend chooses one)")
        how = ("The installer is one program, {windows_name}: a 64-bit Windows program (its\n"
               "Python and compiler are 64-bit) that builds the 32-bit game. Double-click it: a window leads through the\n"
               "steps (checks, disc image, undub, key, folder) and runs the installer. The first start unpacks it once\n"
               "(about 270 MB, a few seconds) into %LOCALAPPDATA%\\SakuraWarsV-installer; later starts use that folder.\n"
               "\"{windows_name} --setup-clean\" deletes it; \"--setup-extract FOLDER\" unpacks everything\n"
               "(this README among it) into a folder of your choice; \"--setup-info\" says where the cache is.\n\n"
               "It is not code-signed (that needs a paid certificate tied to a verified identity), so Windows SmartScreen\n"
               "may say \"Windows protected your PC\" the first time: choose \"More info\", then \"Run anyway\". Check that the\n"
               "download is the real one: its SHA-256 must be the one published with the release (SHA256SUMS); in\n"
               "PowerShell: Get-FileHash {windows_name}\n"
               "A few virus scanners that judge by guesswork flag unsigned programs that unpack themselves; the release\n"
               "also has this installer as a plain .zip (start SakuraWarsV-setup.exe in it).\n\n"
               "With arguments it is the command line, in the window it was started from (cmd or PowerShell):")

        inside = ("  payload/runtime    sakurawars5.exe (the platform part; it loads swvgame.dll, the game's program, which is\n"
                  "                     built on your machine), webgpu_dawn.dll and initial_pipeline_cache.db (the render\n"
                  "                     states the game compiles in the background at start; no game data)\n"
                  "  payload/toolchain  clang and lld-link from the LLVM project (Apache-2.0 with LLVM exception)\n"
                  "  gui/               the installer's window, run with the Python in python/\n"
                  "  python/            Python 3.12 with Tcl/Tk (python-build-standalone), used only by the installer\n"
                  "  payload/undub      makes the undub from your PS2 discs (with the undub patcher's code and recipe)\n")
    names = artifact_names(release_version_cached())
    return needs, how.replace("{linux_name}", names["linux"]).replace("{windows_name}", names["windows"]), inside


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for c in iter(lambda: f.read(1 << 22), b""):
            h.update(c)
    return h.hexdigest()


def stage_python(stage, target, archive, licdir):
    """python/ (python-build-standalone, pruned) and its licences. Returns the interpreter, relative to stage."""
    import tarfile
    name, want = PYTHON_ARCHIVES[target]
    archive = Path(archive)
    got = sha256_file(archive)
    if got != want:
        die(f"{archive}: SHA-256 {got}, expected {want} ({name} of python-build-standalone {PBS_RELEASE})")
    py = stage / "python"
    with tarfile.open(archive, "r:gz") as tar:
        if any(not (m.name + "/").startswith("python/") for m in tar):
            die(f"{archive.name} is not laid out as expected")
        tar.extractall(stage, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    lib = next(py.glob("lib/python3.*"), None) if target == "linux" else py / "Lib"
    if not lib or not lib.is_dir():
        die(f"{archive.name}: no Python library folder")
    for sub in PY_UNUSED:
        p = lib / sub
        if p.is_dir():
            shutil.rmtree(p)
    for pattern in PY_UNUSED_BESIDE[target]:
        for p in py.glob(pattern):
            shutil.rmtree(p) if p.is_dir() and not p.is_symlink() else p.unlink()
    if target == "linux":
        interp = next((p for p in sorted(py.glob("bin/python3.*")) if not p.name.endswith("-config")), None)
        for p in py.glob("bin/*"):
            if p != interp:
                p.unlink()
        licence = lib / "LICENSE.txt"
    else:
        interp = py / "python.exe"
        for need in ("pythonw.exe", "DLLs/_tkinter.pyd", "DLLs/tcl86t.dll", "DLLs/tk86t.dll"):
            if not (py / need).exists():
                die(f"{archive.name}: {need} is missing (no tkinter?)")
        licence = py / "LICENSE.txt"
    for p in list(py.rglob("__pycache__")):
        shutil.rmtree(p)
    if not interp or not interp.is_file() or not licence.is_file():
        die(f"{archive.name}: no interpreter or no LICENSE.txt")
    lic = stage / "licences"
    shutil.copy(licence, lic / "LICENSE-Python.txt")
    licdir = Path(licdir) if licdir else None
    for lname in PBS_LICENCES_FOR[target]:
        src = licdir / lname if licdir else None
        if not src or not src.is_file():
            die(f"--python-licences DIR: {lname} is missing (python-build-standalone {PBS_RELEASE}'s licence files)")
        if sha256_file(src) != PBS_LICENCES[lname]:
            die(f"{src}: SHA-256 differs from the pinned one")
        shutil.copy(src, lic / f"LICENSE-python-{lname.replace('LICENSE.', '').replace('.txt', '')}.txt")
    if target == "linux":
        shutil.copy(licdir / "tk-9.0.4-license.terms", lic / "LICENSE-python-tk.txt")
    else:
        tkl = next(py.glob("tcl/tk8*/license.terms"), None)
        if not tkl:
            die(f"{archive.name}: Tk's license.terms not found")
        shutil.copy(tkl, lic / "LICENSE-python-tk.txt")
        (lic / "NOTICE-Microsoft-Visual-C++-runtime.txt").write_text(
            "python/vcruntime140.dll and python/vcruntime140_1.dll are Microsoft's Visual C++ runtime, which the Python\n"
            "in python/ is built with and needs. They are Microsoft \"Distributable Code\" (Visual C++ Runtime Files,\n"
            "https://learn.microsoft.com/visualstudio/releases/2022/redistribution) and are passed on unchanged, as\n"
            "python-build-standalone ships them.\n")
    (lic / "NOTICE-Python.txt").write_text(
        f"python/ is CPython 3.12 as built by python-build-standalone {PBS_RELEASE} ({PBS_URL}),\n"
        f"{name}, pruned of what the installer does not use (tests, pip, IDLE, the Tk demos).\n"
        "It runs only the installer's window and the undub builder. LICENSE-Python.txt is CPython's licence;\n"
        "LICENSE-python-*.txt are those of the libraries linked into it (Tcl/Tk among them).\n")
    n = sum(1 for p in py.rglob("*") if p.is_file())
    log(f"python: {interp.relative_to(stage)} ({n} files, {sum(p.stat().st_size for p in py.rglob('*') if p.is_file()) / 1e6:.1f} MB)")
    return interp.relative_to(stage).as_posix()


def stage_undub(stage, payload, repo, commit):
    """payload/undub: the undub builder and the undub patcher's code, recipe and patches from a pinned commit"""
    import tarfile
    import io
    repo = Path(repo).resolve()
    full = run(["git", "-C", repo, "rev-parse", "--verify", f"{commit}^{{commit}}"], capture=True).stdout.strip()
    date = run(["git", "-C", repo, "show", "-s", "--format=%cs", full], capture=True).stdout.strip()
    data = subprocess.run(["git", "-C", str(repo), "archive", "--format=tar", full, *UNDUB_PATCHER], stdout=subprocess.PIPE, check=True).stdout
    dest = payload / "undub"
    dest.mkdir(parents=True)
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        tar.extractall(dest, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    shutil.move(str(dest / "LICENSE"), stage / "licences" / "LICENSE-sakura-wars-v-wii-undub.txt")
    shutil.copy(INST / "undub" / "swv_undub.py", dest / "swv_undub.py")
    recipe = json.loads((dest / "patcher/recipe.json").read_text())
    (dest / "patcher" / "VERSION.txt").write_text(
        f"sakura-wars-v-wii-undub {full[:12]} ({date}): patcher/lib (rofs, sfc, sfd, afs, vcdiff), recipe.json "
        f"({len(recipe['steps'])} steps + {len(recipe['jpn_disc']['steps'])} optional), patches/\n"
        f"commit {full}\n")
    npatch = len(list((dest / "patcher/patches").glob("*")))
    log(f"undub: patcher of sakura-wars-v-wii-undub {full[:12]} ({date}): {npatch} patches, {len(recipe['steps'])} recipe steps")
    return full


def stage_gui(stage, payload, target, a, work):
    """the GUI, its Python and launcher, the undub builder. Returns the manifest entries it adds."""
    if not a.python_archive:
        die("--python-archive PBS.tar.gz is needed for the GUI (or --no-gui): python-build-standalone "
            f"{PBS_RELEASE}, {PYTHON_ARCHIVES[target][0]}, from {PBS_URL}")
    interp = stage_python(stage, target, a.python_archive, a.python_licences)
    commit = stage_undub(stage, payload, a.undub_repo, a.undub_commit or pins.UNDUB_COMMIT_FULL)
    gui = stage / "gui"
    gui.mkdir()
    for f in ("swv_install_gui.py", "swv_engine.py"):
        shutil.copy(INST / "gui" / f, gui / f)
    if target == "linux":
        tcl = next((stage / "python").glob("lib/tcl[89]*"), None)
        tk = next((stage / "python").glob("lib/tk[89]*"), None)
        if not tcl or not tk:
            die("the Python has no Tcl/Tk library folders")
        launcher = stage / "install-gui"
        launcher.write_text(
            "#!/bin/sh\n"
            "# The installer's window (gui/swv_install_gui.py), with the Python that comes with the installer.\n"
            "# Without a window: ./swv-install --help\n"
            'here="$(dirname "$(readlink -f "$0")")"\n'
            f'TCL_LIBRARY="$here/python/{tcl.relative_to(stage / "python").as_posix()}"\n'
            f'TK_LIBRARY="$here/python/{tk.relative_to(stage / "python").as_posix()}"\n'
            "export TCL_LIBRARY TK_LIBRARY\n"
            "unset TCLLIBPATH PYTHONHOME PYTHONPATH\n"
            "# The system's Python 3.8+ with tkinter is used when there is one: its Tk draws with the desktop's fonts\n"
            "# (the bundled Tk has only the X server's core fonts). SWV_GUI_PYTHON=bundled always takes the bundled one.\n"
            'if [ "${SWV_GUI_PYTHON:-auto}" != bundled ] && command -v python3 >/dev/null 2>&1 &&\n'
            "   env -u TCL_LIBRARY -u TK_LIBRARY python3 -I -c 'import sys, tkinter; sys.exit(sys.version_info < (3, 8))' >/dev/null 2>&1; then\n"
            '    unset TCL_LIBRARY TK_LIBRARY\n'
            '    exec python3 -I "$here/gui/swv_install_gui.py" "$@"\n'
            "fi\n"
            f'exec "$here/{interp}" -I "$here/gui/swv_install_gui.py" "$@"\n')
        launcher.chmod(0o755)
        r = subprocess.run([str(stage / interp), "-I", "-c", "import sys, tkinter, hashlib, concurrent.futures, json; "
                            "print(sys.version.split()[0], tkinter.Tcl().eval('info patchlevel'))"],
                           stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                           env={**os.environ, "TCL_LIBRARY": str(tcl), "TK_LIBRARY": str(tk)})
        if r.returncode != 0:
            die("the staged Python does not start or has no tkinter:\n" + r.stdout)
        log(f"python check: Python {r.stdout.strip().replace(' ', ' with Tcl ')}")
        for p in list((stage / "python").rglob("__pycache__")):
            shutil.rmtree(p)
    elif a.zip:   # the folder form's launcher (the one-program form starts the window itself)
        xwin = a.xwin
        inc = [f"/imsvc{xwin}/crt/include", f"/imsvc{xwin}/sdk/include/ucrt", f"/imsvc{xwin}/sdk/include/um", f"/imsvc{xwin}/sdk/include/shared"]
        lib = [f"/libpath:{xwin}/crt/lib/x86", f"/libpath:{xwin}/sdk/lib/um/x86", f"/libpath:{xwin}/sdk/lib/ucrt/x86"]
        obj = work / "installer-obj" / "gui_launcher.obj"
        obj.parent.mkdir(parents=True, exist_ok=True)
        run(["clang-cl", "--target=i686-pc-windows-msvc", "/nologo", "/O2", "/MT", "/W3", "/D_CRT_SECURE_NO_WARNINGS", "/DUNICODE", "/D_UNICODE",
             f"/clang:-ffile-prefix-map={PORT}=.", *inc, f"/Fo{obj}", "/c", INST / "win/gui_launcher.c"])
        res = win_resource(work, "setup-window", "Sakura Wars V PC port: installer", "SakuraWarsV-setup.exe")
        run(["lld-link", "/nologo", f"/out:{stage / 'SakuraWarsV-setup.exe'}", "/subsystem:windows", "/entry:wWinMainCRTStartup", "/machine:x86",
             "/Brepro", "/manifest:no", *lib, obj, res, "kernel32.lib", "user32.lib"])
    log(f"gui: {', '.join(sorted(p.name for p in gui.iterdir()))}; launcher {'install-gui' if target == 'linux' else 'the setup program'}")
    return {"python": interp, "undub_patcher": commit}


GAME_DATA_PATTERNS = (".iso", ".wbfs", ".rvz", ".ciso", ".wia", ".gcz", ".dol", ".png", ".jpg", ".jpeg", ".bmp", ".tpl", ".brsar", ".sfd", ".adx",
                      ".afs", ".bin", ".dat", ".thp", ".brstm", ".arc", ".szs", ".inc", ".elf", ".rel", ".htx", ".tga")


PSO_DB = "initial_pipeline_cache.db"


def stage_pso_list(b, payload, skip):
    """The pipeline pre-warm list (docs/gfx_bridge.md, "Pipelines and caches"): platform/gfx/pso_list.txt, made by a
    developer from coverage runs and committed, becomes payload/runtime/initial_pipeline_cache.db; swv-install copies
    runtime/ next to the program, where aurora reads it at start. Text only in, no game file needed. A list made for
    another pipeline stamp than the build's would be ignored by the game: refused here (--no-pso-list ships none)."""
    lst = PORT / "platform/gfx/pso_list.txt"
    stamp_file = b.dir / "pso_stamp.txt"
    if skip:
        log("pipeline pre-warm list: not shipped (--no-pso-list)")
        return
    if not lst.is_file() or not stamp_file.is_file():
        die(f"pipeline pre-warm list: {lst} or {stamp_file} missing (--no-pso-list to package without it)")
    stamp = stamp_file.read_text().strip()
    list_stamp, rows = pso_list.read_list(lst)
    if list_stamp != stamp:
        die(f"pipeline pre-warm list {lst.relative_to(PORT)} was made for pipeline stamp {list_stamp}, the build has "
            f"{stamp}: regenerate it (docs/release.md, 'Pipeline pre-warm list'), or --no-pso-list")
    rt = payload / "runtime"
    rt.mkdir(exist_ok=True)
    pso_list.write_db(rt / PSO_DB, stamp, rows)
    log(f"pipeline pre-warm list: {len(rows)} configurations, stamp {stamp} -> payload/runtime/{PSO_DB}")


def check_pso_db(path):
    """What initial_pipeline_cache.db may hold: aurora's three tables, rows that are pipeline configurations of one
    size per type and version, each starting with its version, and no text (no run of 8 printable bytes)."""
    import sqlite3
    con = sqlite3.connect(f"file:{path}?mode=ro", uri=True)
    try:
        tables = sorted(r[0] for r in con.execute("SELECT name FROM sqlite_master WHERE type IN ('table', 'view', 'trigger')"))
        if tables != ["aurora_schema", "pipeline_cache", "swv_stamp"]:
            return f"unexpected tables {tables}"
        sizes, longest, n = {}, 0, 0
        for t, ver, size, blob in con.execute("SELECT type, config_version, config_size, config FROM pipeline_cache"):
            blob = bytes(blob)
            n += 1
            if t not in (0, 1) or size != len(blob) or len(blob) < 4 or int.from_bytes(blob[:4], "little") != ver:
                return f"row {n}: not a pipeline configuration"
            if sizes.setdefault((t, ver), size) != size:
                return f"row {n}: size {size} differs from the other rows of type {t}"
            longest = max(longest, pso_list.longest_printable(blob))
        if longest >= 8:
            return f"a row holds a run of {longest} printable bytes"
        stamp = con.execute("SELECT value FROM swv_stamp").fetchall()
        if len(stamp) != 1 or not re.fullmatch(r"[0-9A-Za-z._-]{1,64}", stamp[0][0] or ""):
            return "swv_stamp is not one stamp"
    finally:
        con.close()
    log(f"pipeline list check: {path.name}: {n} pipeline configurations ({', '.join(f'type {t} v{v}: {s} bytes' for (t, v), s in sorted(sizes.items()))}), no text")
    return None


def check_no_game_content(stage, game_defined, windows, allowed=()):
    """Refuses to finish when game data / art, dol-derived includes or compiled game code are in the artifact.
    allowed: relative paths of files of ours that have such a type (the AppImage's icon, drawn by this script)."""
    bad = []
    binaries = []
    for root, _d, files in os.walk(stage):
        for f in files:
            p = Path(root) / f
            rel = p.relative_to(stage)
            ext = p.suffix.lower()
            if ext in GAME_DATA_PATTERNS and not (ext == ".inc" and "payload/src/compat" in str(rel)) and str(rel) not in allowed:
                bad.append(f"{rel} (game data / image / dol-derived file type)")
            if ext in (".db", ".sqlite", ".sqlite3"):
                err = check_pso_db(p) if p.name == PSO_DB else "only initial_pipeline_cache.db may be a database"
                if err:
                    bad.append(f"{rel}: {err}")
            if ext in (".o", ".obj", ".a", ".lib", ".so", ".dll", ".exe") or (os.access(p, os.X_OK) and ext == ""):
                binaries.append(p)
    # object code: nothing shipped may define a symbol that the game's translation units define
    hits = {}
    for f, t, name in nm([p for p in binaries if p.suffix.lower() in (".o", ".obj", ".a", ".lib")]):
        if t.isupper() and t not in "UN" and name in game_defined:
            hits.setdefault(f, []).append(name)
    for f, names in hits.items():
        bad.append(f"{os.path.relpath(f, stage)} defines {len(names)} game symbol(s), e.g. {names[0]}")
    # linked images cannot be listed by symbol; they are made by this script from non-game inputs. As a second
    # line of defence look for the game's own log strings in them.
    markers = (b"GnkMsPlayBGM", b"(CMLS)/GameFileCreate", b"slgUnitDamageInstantDeath")
    for p in binaries:
        if p.suffix.lower() in (".exe", ".dll", ".so") or p.suffix == "":
            data = p.read_bytes()
            for m in markers:
                if m in data and not p.name.startswith("swv-install"):
                    bad.append(f"{p.relative_to(stage)} contains the game string {m.decode()}")
    if bad:
        die("the artifact must not contain game content:\n  " + "\n  ".join(bad))
    log(f"content check: {len(binaries)} binaries, no game data, art, dol-derived file or game object code found")
    return binaries


GLIBC_BASELINE = (2, 34)  # RHEL 9 / Ubuntu 22.04 (2.35) / Debian 12 (2.36); docs/installer.md, "glibc / libstdc++ baseline"


def check_glibc_baseline(undefined):
    """The shipped platform objects are linked on the user's machine against the user's glibc. A symbol they
    need must exist there by name, so what counts is the glibc version in which each name first appeared (the
    lowest version node the build machine's libc / libm export it under), not the version the build machine
    would bind it to. Fails when that is above GLIBC_BASELINE."""
    def key(v):
        return tuple(int(x) for x in re.findall(r"\d+", v))
    intro = {}
    for lib in ("libc.so.6", "libm.so.6"):
        path = subprocess.run(["clang", "-m32", f"-print-file-name={lib}"], stdout=subprocess.PIPE, text=True).stdout.strip()
        r = subprocess.run(["llvm-objdump", "-T", os.path.realpath(path)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        for line in r.stdout.splitlines():
            m = re.search(r"\s\(?(GLIBC_[\d.]+)\)?\s+(\S+)$", line)
            if m and "*UND*" not in line:
                v, n = m.groups()
                if n not in intro or key(v) < key(intro[n]):
                    intro[n] = v
    if len(intro) < 1000:
        die("could not read the symbol versions of the build machine's 32-bit glibc")
    need = {}
    for u in undefined:
        if u in intro:
            need.setdefault(intro[u], []).append(u)
    top = max(need, key=key)
    above = {v: sorted(n) for v, n in need.items() if key(v) > GLIBC_BASELINE}
    if above:
        die("the platform objects need glibc symbols newer than the baseline "
            f"{'.'.join(map(str, GLIBC_BASELINE))} (define them in installer/linux/glibc_compat.c or raise GLIBC_BASELINE): {above}")
    log(f"glibc baseline: the newest glibc symbols the platform objects need are from {top} ({', '.join(sorted(need[top])[:6])}); "
        f"baseline {'.'.join(map(str, GLIBC_BASELINE))}")


# DLLs that every Windows 10 / 11 has (what the host exe and Dawn import); anything else must be shipped next to them
WINDOWS_SYSTEM_DLLS = {"kernel32.dll", "user32.dll", "gdi32.dll", "advapi32.dll", "shell32.dll", "ole32.dll", "oleaut32.dll",
                       "imm32.dll", "version.dll", "winmm.dll", "setupapi.dll", "dxgi.dll", "d3d11.dll", "d3d12.dll",
                       "ntdll.dll", "ws2_32.dll", "shlwapi.dll", "cfgmgr32.dll", "hid.dll", "dwmapi.dll", "uxtheme.dll",
                       "bcrypt.dll", "crypt32.dll", "comdlg32.dll", "dbghelp.dll", "psapi.dll", "userenv.dll", "secur32.dll",
                       "d3dcompiler_47.dll", "dcomp.dll", "dinput8.dll", "xinput1_4.dll"}


def check_windows_imports(folder, extra=()):
    """Every DLL the shipped programs import is part of Windows or ships next to them. (A clean build once made an
    exe that needed libpng16.dll, cmake/aurora.cmake; the VC++ runtime DLLs must never be imported either.)"""
    here = {p.name.lower() for p in folder.iterdir()} | {e.lower() for e in extra}
    bad = []
    for p in sorted(folder.glob("*")):
        if p.suffix.lower() not in (".exe", ".dll"):
            continue
        r = subprocess.run(["llvm-readobj", "--coff-imports", str(p)], stdout=subprocess.PIPE, text=True)
        for name in sorted({m.lower() for m in re.findall(r"^\s*Name: (\S+\.dll)$", r.stdout, re.M | re.I)}):
            if name not in WINDOWS_SYSTEM_DLLS and name not in here and not name.startswith("api-ms-win-"):
                bad.append(f"{p.name} imports {name}")
    if bad:
        die("the Windows programs import DLLs that are neither part of Windows nor shipped:\n  " + "\n  ".join(bad))
    log(f"imports check: {', '.join(p.name for p in sorted(folder.glob('*.dll')) + sorted(folder.glob('*.exe')))} import only Windows' DLLs and each other")


def check_no_common_key(paths, work):
    """Refuses to finish when a shipped file contains the Wii common key, in binary or as text. The key itself
    is not known here: every 16-byte window (and every text spelling of 16 bytes) is hashed and compared with
    the key's fingerprint, installer/keyscan.py."""
    exe = keyscan.build(work / "keyscan")
    forms = keyscan.self_test(exe, work / "keyscan")
    files = keyscan.walk(paths)
    hits = keyscan.scan(exe, files)
    if hits:
        die("the artifact must not contain the Wii common key:\n  " + "\n  ".join(hits))
    log(f"key check: {len(files)} files, {sum(f.stat().st_size for f in files) / 1e6:.1f} MB scanned window by window against the key's "
        f"fingerprint (scanner self test: {forms} forms detected): the Wii common key is not in the artifact")
    # the same scanner with another fingerprint: the dol's sound envelope table (SND_TABLE_SHA256_16)
    for order, fp in SND_TABLE_SHA256_16.items():
        hits = keyscan.scan(exe, files, env={**os.environ, "KEYSCAN_TEST_SHA256": fp})
        if hits:
            die(f"the artifact must not contain the game's sound envelope table ({order}):\n  " + "\n  ".join(hits))
    log("table check: the game's sound envelope table (main.dol 0x803D5410) is not in the artifact, in either byte order")


def build_identity():
    """What must not be in a release: the home directory of whoever packages, and their user name as a path
    component. Taken from the environment at run time; nothing is hard-coded. Returns [(description, regex)]."""
    import getpass
    import pwd
    homes = {str(Path.home()), os.path.realpath(Path.home())}
    users = set()
    try:
        users.add(getpass.getuser())
        ent = pwd.getpwuid(os.getuid())
        users.add(ent.pw_name)
        homes.add(ent.pw_dir)
    except (KeyError, OSError):
        pass
    for v in ("USER", "LOGNAME"):
        if os.environ.get(v):
            users.add(os.environ[v])
    pats = []
    # A system account's home (a pipeline's container runs as root: /root) names no person, and "/root" is also a
    # plain part of other paths (the official clang.exe holds ".../devtoolset-9/root/usr"): not looked for.
    impersonal = {"/root", "/nonexistent", "/var/empty", "/home/gitlab-runner", "/builds"}
    for h in sorted(h.rstrip("/") for h in homes if h and h.rstrip("/") and h.rstrip("/") not in impersonal):
        for enc, tag in (("utf-8", ""), ("utf-16-le", " (UTF-16)")):
            alts = {h.encode(enc), h.replace("/", "\\").encode(enc)}
            pats.append((f"the home directory{tag}", re.compile(b"|".join(re.escape(x) for x in sorted(alts)))))
    # "root" as a path component says nothing about a person (and /root is covered by the home directory above)
    for u in sorted(u for u in users if u and u != "root"):
        for enc, tag in (("utf-8", ""), ("utf-16-le", " (UTF-16)")):
            sep = "(?:" + "|".join(re.escape(c.encode(enc)).decode("latin-1") for c in "/\\") + ")"
            end = "(?:" + "|".join(re.escape(c.encode(enc)).decode("latin-1") for c in "/\\\0\"'\n\r :;,)>") + ")"
            pats.append((f"the user name as a path component{tag}",
                         re.compile((sep + re.escape(u.encode(enc)).decode("latin-1") + end).encode("latin-1"))))
    return pats


def check_no_build_paths(stage):
    """Refuses to finish when any shipped file, binary or text, names the packaging machine's user: the home
    directory path, or the user name as a path component (/NAME/, \\NAME\\). Release builds come from
    tools/build_release.sh, whose path maps keep such paths out of every object (cmake/release.cmake)."""
    pats = build_identity()
    bad = []
    files = [p for p in sorted(stage.rglob("*")) if p.is_file()]
    for p in files:
        data = p.read_bytes()
        for what, rx in pats:
            hits = rx.findall(data)
            if hits:
                at = rx.search(data).start()
                ctx = data[max(0, at - 24):at + 72]
                ctx = "".join(chr(c) if 32 <= c < 127 else "." for c in ctx)
                bad.append(f"{p.relative_to(stage)}: {what}, {len(hits)} time(s), first: ...{ctx}...")
                break  # one line per file
    if bad:
        die("shipped files name the packaging machine's user (build the inputs with tools/build_release.sh):\n  " + "\n  ".join(bad[:40]))
    log(f"path check: {len(files)} files, binary and text: no home directory and no user name of the packaging machine")


def tree_listing(stage):
    rows = {}
    total = 0
    for root, _d, files in os.walk(stage):
        for f in files:
            p = Path(root) / f
            parts = p.relative_to(stage).parts
            depth = 2 if parts[0] == "payload" else 1
            key = "/".join(parts[:depth]) + ("/" if len(parts) > depth else "")
            rows.setdefault(key, [0, 0])
            rows[key][0] += p.stat().st_size
            rows[key][1] += 1
            total += p.stat().st_size
    log(f"artifact contents ({total / 1e6:.1f} MB unpacked):")
    for k in sorted(rows):
        log(f"    {rows[k][0] / 1e6:8.2f} MB  {rows[k][1]:5d} file(s)  {k}")


def assets_table(decomp):
    """(header name, address, size) of the dtk 'extract' entries of the decomp configuration"""
    cfg = (decomp / "config/SAKENS/config.yml").read_text()
    syms = (decomp / "config/SAKENS/symbols.txt").read_text()
    out = []
    for m in re.finditer(r"- symbol: (\w+)\n\s+binary: \S+\n\s+header: (\S+)", cfg):
        sym, header = m.group(1), m.group(2)
        s = re.search(rf"^{re.escape(sym)} = \.\w+:0x([0-9A-Fa-f]+); // .*size:0x([0-9A-Fa-f]+)", syms, re.M)
        if not s:
            die(f"symbol {sym} of the extract list not found in symbols.txt")
        out.append((header, int(s.group(1), 16), int(s.group(2), 16)))
    return out


def assets_sha1(assets_inc, table):
    """SHA-1 over the dol byte ranges of the asset includes, in assets.txt order (from dtk's includes)"""
    h = hashlib.sha1()
    for header, _addr, size in table:
        data = bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", (assets_inc / header).read_text()))
        if len(data) != size:
            die(f"{header}: {len(data)} bytes, expected {size}")
        h.update(data)
    return h.hexdigest()


def checked_assets_sha1(assets_inc, decomp, placeholder):
    if placeholder:
        return ASSETS_SHA1
    got = assets_sha1(assets_inc, assets_table(decomp))
    inc = assets_inc / "assets/lbl_803D5410.inc"
    if inc.is_file():   # the fingerprints of the table scan (check_no_common_key) belong to the real table
        t = bytes(int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]{2})", inc.read_text()))
        le = b"".join(t[i:i + 4][::-1] for i in range(0, len(t), 4))
        if [hashlib.sha256(t[:16]).hexdigest(), hashlib.sha256(le[:16]).hexdigest()] != list(SND_TABLE_SHA256_16.values()):
            die(f"{inc}: its first 16 bytes do not have the fingerprints SND_TABLE_SHA256_16")
    if got != ASSETS_SHA1:
        die(f"the asset includes' SHA-1 is {got}, not ASSETS_SHA1 {ASSETS_SHA1}: a different dol, or the decomp's extract "
            "list changed (then update ASSETS_SHA1 from a build with the real includes)")
    return got


def release_version(a):
    """the release a package is stamped with: --release, else the tag of a pipeline (v0.1.0 -> 0.1.0), else
    0.0.0+<short commit>"""
    v = getattr(a, "release", None) or os.environ.get("CI_COMMIT_TAG", "")
    if v.startswith("v"):
        v = v[1:]
    if not v:
        r = subprocess.run(["git", "-C", str(PORT), "rev-parse", "--short=10", "HEAD"], stdout=subprocess.PIPE, text=True)
        v = "0.0.0+" + (r.stdout.strip() or "unknown")
    if not re.fullmatch(r"[0-9A-Za-z.+-]+", v):
        die(f"release version {v!r}: only letters, digits and . + -")
    return v


def git_rev(path):
    r = subprocess.run(["git", "-C", str(path), "rev-parse", "--short", "HEAD"], stdout=subprocess.PIPE, text=True)
    d = subprocess.run(["git", "-C", str(path), "status", "--porcelain", "--untracked-files=no"], stdout=subprocess.PIPE, text=True)
    return r.stdout.strip() + ("+modified" if d.stdout.strip() else "")


# ---------------------------------------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("target", choices=("linux", "windows"))
    ap.add_argument("--build", help="existing build directory of the port for the target (default: build-release-<target>, tools/build_release.sh)")
    ap.add_argument("--shared-libstdcxx", action="store_true",
                    help="linux: leave the C++ runtime to the user's libstdc++.so.6 instead of linking the build machine's static libstdc++ into swv_platform.o")
    ap.add_argument("--work", help="scratch directory (default: build-inst-<target> in the port root)")
    ap.add_argument("--out", default=str(PORT / "dist"))
    ap.add_argument("--llvm-win", help="unpacked official LLVM Windows release (bin/clang.exe, bin/lld-link.exe, lib/clang/N/include)")
    ap.add_argument("--xwin", default=os.environ.get("XWIN_DIR", str(Path.home() / ".cache/xwin-x86")))
    ap.add_argument("--objects-sha256", default="", help="windows: SHA-256 of the game objects as built by the bundled compiler (from install.log)")
    ap.add_argument("--no-archive", action="store_true")
    ap.add_argument("--no-gui", action="store_true", help="the command-line installer only (no window, no Python, no undub builder)")
    ap.add_argument("--python-archive", help="python-build-standalone archive for the target (install_only_stripped; SHA-256 pinned here)")
    ap.add_argument("--python-licences", help="folder with python-build-standalone's LICENSE.*.txt and tk-9.0.4-license.terms (SHA-256 pinned here)")
    ap.add_argument("--undub-repo", default=str(PORT.parent / "sakura-wars-v-wii-undub"), help="the undub repository (its patcher is vendored)")
    ap.add_argument("--undub-commit", default=None, help="the commit of the undub repository to take the patcher from")
    ap.add_argument("--appimagetool", help="linux: appimagetool 1.9.1 (appimagetool-x86_64.AppImage; SHA-256 pinned here)")
    ap.add_argument("--appimage-runtime", help="linux: the AppImage type2 runtime 20251108 (runtime-x86_64; SHA-256 pinned here)")
    ap.add_argument("--appimage-runtime-licence", help="linux: that runtime's LICENSE (SHA-256 pinned here)")
    ap.add_argument("--tarball", action="store_true", help="linux: also the folder as a .tar.xz (the AppImage's contents)")
    ap.add_argument("--zip", action=argparse.BooleanOptionalAction, default=True,
                    help="windows: also the folder as a .zip (the setup program's contents; default on, --no-zip leaves it out)")
    ap.add_argument("--release", help="the release version the package is stamped with (default: the pipeline's tag v*, else 0.0.0+<commit>)")
    ap.add_argument("--no-pso-list", action="store_true", help="ship no pipeline pre-warm list (platform/gfx/pso_list.txt; "
                    "needed only while the list is stale for the build, docs/release.md)")
    ap.add_argument("--reuse-payload", help="developer: take payload/ and licences/ from this staged tree of an earlier run (the platform "
                    "part, sources, lists) instead of building them; the installer programs, the GUI and the Python are made new")
    ap.add_argument("--downloads", help="the folder installer/fetch_deps.py filled: the defaults of --python-archive, "
                    "--python-licences, --appimagetool, --appimage-runtime(-licence), --llvm-win")
    a = ap.parse_args()
    release_version_cached(a)  # before anything stamps a file with it
    if a.downloads:
        d = Path(a.downloads).resolve()
        a.python_archive = a.python_archive or str(d / pins.FILES[f"python-{a.target}"][0])
        a.python_licences = a.python_licences or str(d / "pbs-licences")
        a.appimagetool = a.appimagetool or str(d / pins.FILES["appimagetool"][0])
        a.appimage_runtime = a.appimage_runtime or str(d / pins.FILES["appimage-runtime"][0])
        a.appimage_runtime_licence = a.appimage_runtime_licence or str(d / pins.FILES["appimage-runtime-licence"][0])
        a.llvm_win = a.llvm_win or str(d / pins.LLVM_WINDOWS_DIR)
    if a.reuse_payload:
        return main_reuse(a)

    windows = a.target == "windows"
    b = Build(a.build or (PORT / ("build-release-windows" if windows else "build-release-linux")), windows)
    cache = (b.dir / "CMakeCache.txt").read_text(errors="replace") if (b.dir / "CMakeCache.txt").exists() else ""
    if not re.search(r"^SWV_RELEASE_BUILD:BOOL=(ON|1|TRUE)$", cache, re.M | re.I):
        log(f"NOTE: {b.dir} is not a release build (tools/build_release.sh): its third-party objects carry build paths, "
            "and the path check at the end will refuse the result")
    work = Path(a.work or PORT / f"build-inst-{a.target}").resolve()
    name = f"SakuraWarsV-installer-{'windows-x86' if windows else 'linux-i686'}"
    stage = work / name
    if stage.exists():
        shutil.rmtree(stage)
    payload = stage / "payload"
    (payload / "platform").mkdir(parents=True)
    stage_pso_list(b, payload, a.no_pso_list)
    log(f"target {a.target}; build dir {b.dir}; decomp {b.decomp} ({git_rev(b.decomp)}); port {git_rev(PORT)}")
    assets_inc = b.decomp / "build/SAKENS/include"
    if not (assets_inc / "assets").is_dir():
        die(f"{assets_inc}/assets missing (run the decomp's ninja once, or without the disc installer/placeholder_assets.py): "
            "needed for the reference build only")
    placeholder = (assets_inc / "assets" / "PLACEHOLDER.txt").is_file()
    if placeholder:
        log("asset includes: PLACEHOLDERS (no dol): the reference game objects are built with zeros; the recorded object hash "
            "leaves out the units that include them, and assets_sha1 is the constant ASSETS_SHA1")

    build_installer(a.target, work, stage, a.xwin)
    release_version_cached(a)
    stage_docs(stage, payload, a.target, b)

    # ---- game sources and flags
    tus = stage_sources(b, payload, work, windows)
    cflags_c, cflags_cxx = game_flags(b, windows)
    incs = ["-Isrc/compat/include", "-Isrc/decomp/include", "-Isrc/decomp/src"]
    if windows:
        # /GS-, /Zc:threadSafeInit-: no CRT in swvgame.dll. -fno-ident, /Brepro: no compiler build string and no time stamp in the objects, so
        # that they are the same bytes whoever built the compiler (the object hash is checked at install time).
        common = ["/FIsrc/compat/pc_compat.h", "/FIwin/swv_host_imports.h", "/GS-", "/Zc:threadSafeInit-", "/clang:-fno-ident", "/Brepro", "-w"]
        # game code never sees a system header: no SDK / CRT include directory is passed, and none exists here
        cflags_c = [f for f in cflags_c] + incs + common
        cflags_cxx = [f for f in cflags_cxx] + incs + common
        cc_cmd = ["clang-cl"]
    else:
        common = ["-include", "src/compat/pc_compat.h", "-w"]
        cflags_c += incs + common
        cflags_cxx += incs + common
        cc_cmd = ["clang"]
    write_rsp(payload / "cflags_c.rsp", cflags_c)
    write_rsp(payload / "cflags_cxx.rsp", cflags_cxx)
    with open(payload / "tus.txt", "w") as f:
        f.write("# game translation units, in link order: <c|cxx> <path relative to payload/>\n")
        for lang, rel in tus:
            f.write(f"{lang} {rel}\n")
    with open(payload / "assets.txt", "w") as f:
        f.write("# byte ranges of main.dol written as include files: <header> <address> <size> (hex)\n")
        for header, addr, size in assets_table(b.decomp):
            f.write(f"{header} {addr:08X} {size:X}\n")
    if windows:
        (payload / "win").mkdir()
        (payload / "win/swv_host_imports.h").write_text("/* placeholder until the reference build */\n")

    builtin, asset_tus = prune_sources(payload, tus, cc_cmd, windows, assets_inc, work)
    log(f"compiler builtin headers used by the game TUs: {', '.join(builtin)}")

    # ---- reference build of the game (not shipped)
    refdir = work / "ref-obj"
    if refdir.exists():
        shutil.rmtree(refdir)

    if not windows:
        ref_objs = compile_game(payload, tus, cc_cmd, False, refdir, assets_inc)
        game_def, game_und, _types = defined_undefined(ref_objs)
        mapping = recompile_ours(b, work, [])
        objs, lflags, libs = b.link_line()
        new_objs, new_libs = rebuild_archives(b, mapping, objs, libs, work)
        main_def, main_und, _ = defined_undefined(new_objs)
        # the platform part: two relocatable objects, so that the final link has the same input order as the
        # developer build (src/main, game, platform libraries) and with it the same static-initialiser order
        plat = payload / "platform"
        run(["ld.lld", "-m", "elf_i386", "-r", "--strip-debug", "-o", plat / "swv_main.o", *new_objs])
        roots = sorted((game_und | main_und) - game_def - main_def)
        write_rsp(work / "roots.rsp", [x for r in roots for x in ("-u", r)])
        static_libs, shared = [], []
        for tok in new_libs:
            if tok in ("-Xlinker", "--push-state", "--pop-state", "--whole-archive", "--no-whole-archive"):
                continue
            if tok.endswith("libswv_game.a"):
                continue
            if tok in ("--start-group", "--end-group") or tok.endswith(".a"):
                static_libs.append(tok)
            elif ".so" in tok:
                real = os.path.realpath(tok)
                r = subprocess.run(["llvm-readelf", "-d", real], stdout=subprocess.PIPE, text=True)
                m = re.search(r"SONAME\).*\[(.+?)\]", r.stdout)
                shared.append("-l:" + (m.group(1) if m else os.path.basename(real)))
            elif tok.startswith("-l"):
                if tok not in shared:
                    shared.append(tok)
            else:
                die(f"unexpected token on the link line: {tok}")
        # The C++ runtime. Default: the build machine's static libstdc++ goes into swv_platform.o (the archive
        # members the platform part needs), so that the user's link needs no C++ library and the result does not
        # depend on the version of the user's libstdc++.so.6 (docs/installer.md, "glibc / libstdc++ baseline").
        # The game's own C++ uses no library (no exceptions, no RTTI, no standard headers).
        cxx_static = []
        if not a.shared_libstdcxx:
            r = subprocess.run(["clang", "-m32", "-print-file-name=libstdc++.a"], stdout=subprocess.PIPE, text=True)
            cand = r.stdout.strip()
            if not os.path.isabs(cand) or not os.path.isfile(cand):
                die("no 32-bit static libstdc++ (clang -m32 -print-file-name=libstdc++.a): install it or pass --shared-libstdcxx")
            cxx_static = [os.path.realpath(cand)]
            log(f"C++ runtime: static, from {cxx_static[0]}")
            # libstdc++ is GPL-3.0 with the GCC Runtime Library Exception, which is what permits this link
            for exc in (Path("/usr/share/licenses/lib32-gcc-libs/RUNTIME.LIBRARY.EXCEPTION"), Path("/usr/share/licenses/gcc-libs/RUNTIME.LIBRARY.EXCEPTION"),
                        Path("/usr/share/doc/gcc/RUNTIME.LIBRARY.EXCEPTION"), Path("/usr/share/licenses/libstdc++/COPYING.RUNTIME")):
                if exc.is_file():
                    note = ("libstdc++ (the GNU C++ runtime library) is linked statically into payload/platform/swv_platform.o.\n"
                            "It is licensed under the GNU General Public License version 3 with the GCC Runtime Library Exception\n"
                            "below (the GPL itself: https://www.gnu.org/licenses/gpl-3.0.txt).\n\n")
                    for d in (stage / "licences", payload / "docs/licences"):
                        (d / "LICENSE-libstdc++.txt").write_text(note + exc.read_text(errors="replace"))
                    break
            else:
                die("the GCC Runtime Library Exception text was not found on this machine (needed in licences/ for the static libstdc++)")
        else:
            log("C++ runtime: the user's libstdc++.so.6 (--shared-libstdcxx)")
        # glibc baseline: the C23 redirects of the build machine's headers (__isoc23_strtol, ...) are defined in the
        # platform object itself, on top of the functions every glibc has (installer/linux/glibc_compat.c)
        compat = work / "glibc_compat.o"
        run(["clang", "-m32", "-O2", "-ffreestanding", "-fno-builtin", "-fno-ident", f"-ffile-prefix-map={PORT}=.", "-c",
             INST / "linux/glibc_compat.c", "-o", compat])
        run(["ld.lld", "-m", "elf_i386", "-r", "--strip-debug", "-o", plat / "swv_platform.o", f"@{work / 'roots.rsp'}", *static_libs, *cxx_static, compat])
        for o in ("swv_main.o", "swv_platform.o"):  # lld keeps debug sections in -r output
            run(["llvm-objcopy", "--strip-debug", plat / o])
        _pd, plat_und, _pt = defined_undefined([plat / "swv_platform.o", plat / "swv_main.o"])
        check_glibc_baseline(plat_und)
        if cxx_static:
            # nothing that the shared C++ library would have provided may be left undefined
            so = subprocess.run(["clang", "-m32", "-print-file-name=libstdc++.so"], stdout=subprocess.PIPE, text=True).stdout.strip()
            r = subprocess.run(["llvm-nm", "-D", "--defined-only", os.path.realpath(so)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
            cxx_syms = {l.split()[-1].split("@")[0] for l in r.stdout.splitlines() if l.strip()}
            if len(cxx_syms) < 1000:
                die(f"could not read the symbols of the shared libstdc++ ({so}) for the static-link check")
            left = sorted(u for u in plat_und if u in cxx_syms)
            if left:
                die(f"static libstdc++: the platform objects still need C++ runtime symbols, e.g. {left[:5]}")
            shared += ["-lm", "-lpthread"]
        else:
            shared += ["-l:libstdc++.so.6", "-lm", "-lpthread"]
        link = ["-m32", "-no-pie", "-Wl,--no-undefined", "-o", "@OUT@", "platform/swv_main.o", "@OBJS@", "platform/swv_platform.o", *shared]
        with open(payload / "link.rsp", "w") as f:
            f.write("\n".join(link) + "\n")
        with open(payload / "preflight.rsp", "w") as f:
            f.write("\n".join(["-m32", "-no-pie", *shared]) + "\n")
        sdl_shared = any("SDL3" in x for x in shared)
        if sdl_shared:
            needs_txt = "SDL 3, zlib, zstd, libpng, FreeType and a 32-bit Vulkan driver"
            arch, deb, fed = "lib32-sdl3 ", "libsdl3-0:i386 ", "SDL3.i686 "
        else:  # SDL 3 is linked into the game (release builds, cmake/aurora.cmake); it opens X11 / Wayland / sound itself
            needs_txt = ("zlib, zstd, libpng, FreeType, a 32-bit Vulkan driver, and the 32-bit X11 or Wayland and\n"
                         "       sound libraries of the desktop (SDL 3 itself is part of the game)")
            arch, deb, fed = "lib32-libx11 lib32-libxext lib32-wayland lib32-libpulse ", "libx11-6:i386 libwayland-client0:i386 libpulse0:i386 ", \
                "libX11.i686 libwayland-client.i686 pulseaudio-libs.i686 "
        (payload / "preflight_help.txt").write_text(
            "       Building needs clang and the 32-bit C/C++ link environment; running needs the 32-bit\n"
            f"       libraries of {needs_txt}. Install:\n"
            f"         Arch:           clang lib32-glibc lib32-gcc-libs {arch}lib32-zlib lib32-zstd lib32-libpng\n"
            "                         lib32-freetype2 lib32-vulkan-icd-loader + lib32-vulkan-radeon|-intel|lib32-nvidia-utils\n"
            "         Debian/Ubuntu:  dpkg --add-architecture i386; apt install clang gcc-multilib g++-multilib\n"
            f"                         {deb}zlib1g:i386 libzstd1:i386 libpng16-16:i386 libfreetype6:i386\n"
            "                         libvulkan1:i386 mesa-vulkan-drivers:i386\n"
            f"         Fedora:         clang glibc-devel.i686 libstdc++-devel.i686 libgcc.i686 {fed}zlib-ng-compat.i686\n"
            "                         libzstd.i686 libpng.i686 freetype.i686 vulkan-loader.i686 mesa-vulkan-drivers.i686\n"
            "       The complete compiler/linker output is in DEST/.swv-install/build/preflight.log.\n")
        # prove the link with exactly the shipped inputs
        ref_exe = work / "ref-sakurawars5"
        write_rsp(work / "ref-objs.rsp", [str(o) for o in ref_objs])
        ref_link = [x.replace("@OUT@", str(ref_exe)).replace("@OBJS@", f"@{work / 'ref-objs.rsp'}") for x in link]
        run(["clang", *ref_link], cwd=payload)
        log(f"reference link ok ({ref_exe.stat().st_size / 1e6:.1f} MB); swv_platform.o {(plat / 'swv_platform.o').stat().st_size / 1e6:.1f} MB")
        manifest = {
            "target": "linux-i686", "cc": "clang", "cc_mode": "gnu", "link_cmd": "cc", "game_out": "sakurawars5", "exe_name": "sakurawars5",
            "toolchain_help": "Install clang (Arch: clang; Debian/Ubuntu: clang; Fedora: clang).",
        }
    else:
        llvm = Path(a.llvm_win) if a.llvm_win else None
        if not llvm or not (llvm / "bin/clang.exe").exists():
            die("--llvm-win DIR (unpacked official LLVM Windows release with bin/clang.exe) is required")
        # pass 1: our TUs as they are, to learn which game symbols the host refers to
        ref_objs = compile_game(payload, tus, cc_cmd, True, work / "ref-obj-pass1", assets_inc)
        game_def, game_und, game_types = defined_undefined(ref_objs)
        mapping1 = recompile_ours(b, work, [], tag="pass1")
        host_def, host_und, host_types = defined_undefined(list(mapping1.values()))
        host_needs = sorted(s for s in host_und if s in game_def)
        game_data_from_host = sorted(s for s in game_und if s in host_def and host_types.get(s, "T") not in "Tt")
        log(f"host -> game symbols: {len(host_needs)}; game -> host data symbols: {game_data_from_host}")
        strip_ = lambda s: s[1:] if s.startswith("_") else s
        # the game takes these data symbols of the host through the import table (no source change)
        ptmf_null = [s for s in game_data_from_host if strip_(s) == "lbl_803C9750"]
        game_data_from_host = [s for s in game_data_from_host if s not in ptmf_null]
        with open(payload / "win/swv_host_imports.h", "w", newline="\n") as f:
            f.write("/* Generated by installer/package.py. Data objects the game takes from sakurawars5.exe: each use goes\n"
                    "   through the import address table (the declaration `extern T X;` declares the table slot). */\n")
            for s in game_data_from_host:
                f.write(f"#define {strip_(s)} (*_imp__{strip_(s)})\n")
        # host side: the same for every game symbol; function declarations in copies of our sources get `extern`
        hdr = work / "swv_game_imports.h"
        with open(hdr, "w") as f:
            f.write("/* Generated by installer/package.py: game symbols the host takes from swvgame.dll. */\n")
            for s in host_needs:
                f.write(f"#define {strip_(s)} (*_imp__{strip_(s)})\n")
        names = "|".join(re.escape(strip_(s)) for s in host_needs if game_types.get(s, "T") in "Tt")
        decl = re.compile(rf"^(\s*)((?!extern\b|return\b|else\b|case\b|typedef\b|using\b|static\b)[A-Za-z_][\w \t\*&:<>,]*?[\s\*&])({names})\s*\(", re.M)
        srcdir = work / "host-src"
        if srcdir.exists():
            shutil.rmtree(srcdir)
        for t in OUR_TARGETS:
            for e in b.target(t):
                text = Path(e["file"]).read_text()
                new = decl.sub(lambda m: f"{m.group(1)}extern {m.group(2)}{m.group(3)}(", text) if names else text
                if new != text:
                    rel = os.path.relpath(os.path.realpath(e["file"]), os.path.realpath(PORT))
                    out = srcdir / rel
                    out.parent.mkdir(parents=True, exist_ok=True)
                    # the copy keeps resolving the file's own relative includes
                    out.write_text(f'#line 1 "{rel}"\n' + new)
                    e["args"] = e["args"][:-1] + [f"-I{os.path.dirname(os.path.realpath(e['file']))}", str(out)]
                    # keep "-c -- src" ordering: move the -I before -c
                    args = e["args"]
                    inc = args.pop(-2)
                    args.insert(args.index("-c"), inc)
                    log(f"  host source rewritten for the split build (extern on game function declarations): {rel}")
        mapping = recompile_ours(b, work, [], imports_header=hdr, tag="our")
        host_def, host_und, host_types = defined_undefined(list(mapping.values()))
        bad_defs = sorted(s for s in host_def if s.startswith("__imp__"))
        direct = sorted(s for s in host_und if s in game_def)
        if bad_defs or direct:
            die(f"split build: host objects define import slots {bad_defs[:5]} or still refer to game symbols directly {direct[:5]}; "
                "declare game functions with `extern` in the port's sources")
        # game stub + host glue (ours)
        winobj = work / "win-obj"
        winobj.mkdir(exist_ok=True)
        stub_flags = ["clang-cl", "--target=i686-pc-windows-msvc", "/nologo", "/O2", "/GS-", "/Zl", "/c", f"/clang:-ffile-prefix-map={PORT}=."]
        run([*stub_flags, f"/Fo{payload / 'win/game_stub.obj'}", INST / "win/game_stub.c"])
        run([*stub_flags, f"/Fo{winobj / 'host_glue.obj'}", INST / "win/host_glue.c"])
        # import library of the game DLL for the host (made from a list of names: the DLL does not exist yet)
        game_exports = [strip_(s) for s in host_needs] + ["swv_game_run_ctors"]
        with open(work / "swvgame_for_host.def", "w") as f:
            f.write("LIBRARY swvgame.dll\nEXPORTS\n" + "".join(f"  {n} DATA\n" for n in game_exports))
        run(["llvm-dlltool", "-m", "i386", "-d", work / "swvgame_for_host.def", "-l", work / "swvgame_imp.lib", "-D", "swvgame.dll"])
        with open(payload / "win/swvgame.def", "w", newline="\n") as f:
            f.write("LIBRARY swvgame.dll\nEXPORTS\n" + "".join(f"  {n}\n" for n in game_exports))
        # pass 2 of the game with the final flags
        ref_objs = compile_game(payload, tus, cc_cmd, True, refdir, assets_inc)
        game_def, game_und, game_types = defined_undefined(ref_objs)
        stub_def, _su, _st = defined_undefined([payload / "win/game_stub.obj"])
        special = {"__fltused"} | stub_def
        from_host = sorted(s for s in game_und if s not in special)
        with open(work / "host.def", "w") as f:
            f.write("EXPORTS\n")
            for s in from_host:
                if s.startswith("__imp__"):
                    f.write(f"  {s[len('__imp__'):]} DATA\n")
                elif s.startswith("_"):
                    f.write(f"  {s[1:]}\n")
                else:
                    die(f"game needs a symbol with an unexpected decoration: {s}")
        log(f"game -> host symbols: {len(from_host)} (exported by sakurawars5.exe)")
        exported_names = {s[len("__imp__"):] if s.startswith("__imp__") else s[1:] for s in from_host}
        # the host exe
        objs, lflags, libs = b.link_line()
        new_objs, new_libs = rebuild_archives(b, mapping, objs, libs, work)
        new_libs = [l for l in new_libs if "swv_game.lib" not in l]
        rt = payload / "runtime"
        rt.mkdir(exist_ok=True)  # may hold initial_pipeline_cache.db already
        cmd = ["lld-link", "/nologo", *new_objs, str(winobj / "host_glue.obj"), f"/out:{rt / 'sakurawars5.exe'}", f"/implib:{payload / 'win/sakurawars5.lib'}",
               f"/def:{work / 'host.def'}", "/version:0.0", *lflags, *new_libs, str(work / "swvgame_imp.lib"), "/Brepro", "/manifest:no",
               str(win_resource(work, "sakurawars5", "Sakura Wars V PC port", "sakurawars5.exe")),
               # named explicitly so that their symbols are known before the export names are matched: otherwise
               # lld-link binds the export `floor` to the C++ overload ?floor@@YAOO@Z it has already seen
               "libucrt.lib", "libcmt.lib", "libvcruntime.lib"]
        run(cmd, cwd=b.dir)
        r = subprocess.run(["llvm-nm", str(payload / "win/sakurawars5.lib")], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True)
        implib_syms = {l.split()[-1] for l in r.stdout.splitlines() if l.strip()}
        wrong = sorted(n for n in exported_names if f"_{n}" not in implib_syms and f"__imp__{n}" not in implib_syms)
        if wrong:
            die(f"sakurawars5.exe does not export these under their C names: {wrong[:10]}")
        shutil.copy(b.dir / "webgpu_dawn.dll", rt / "webgpu_dawn.dll")
        check_windows_imports(rt, extra={"swvgame.dll"})
        for junk in (payload / "win").glob("*.exp"):
            junk.unlink()
        # game link, proven here with the cross lld-link and exactly the shipped inputs
        link = ["/nologo", "/dll", "/noentry", "/nodefaultlib", "/machine:x86", "/out:@OUT@", "/implib:@BUILD@/swvgame.lib", "/def:win/swvgame.def",
                "/base:0x10000000", "/dynamicbase:no", "/Brepro", "@OBJS@", "win/game_stub.obj", "win/sakurawars5.lib"]
        with open(payload / "link.rsp", "w", newline="\n") as f:
            f.write("\n".join(link) + "\n")
        write_rsp(work / "ref-objs.rsp", [str(o) for o in ref_objs])
        ref_dll = work / "ref-swvgame.dll"
        ref_link = [x.replace("@OUT@", str(ref_dll)).replace("@BUILD@", str(work)).replace("@OBJS@", f"@{work / 'ref-objs.rsp'}") for x in link]
        run(["lld-link", *ref_link], cwd=payload)
        log(f"reference link ok: swvgame.dll {ref_dll.stat().st_size / 1e6:.1f} MB, sakurawars5.exe {(rt / 'sakurawars5.exe').stat().st_size / 1e6:.1f} MB")
        h = hashlib.sha256()
        for i, o in enumerate(ref_objs):
            if i not in asset_tus:   # (swv-install leaves the same units out: objects_sha256_skip)
                h.update(Path(o).read_bytes())
        log(f"game objects SHA-256 with the cross compiler (without the {len(asset_tus)} asset units): {h.hexdigest()}")
        cross_hash = h.hexdigest()
        # bundled toolchain: clang.exe (also the clang-cl driver), lld-link.exe, the builtin headers the game uses
        tc = payload / "toolchain"
        (tc / "bin").mkdir(parents=True)
        shutil.copy(llvm / "bin/clang.exe", tc / "bin/clang.exe")
        shutil.copy(llvm / "bin/lld-link.exe", tc / "bin/lld-link.exe")
        resdirs = sorted((llvm / "lib/clang").iterdir())
        res = tc / "lib/clang" / resdirs[-1].name / "include"
        res.mkdir(parents=True)
        for hname in sorted(set(builtin) | {"stddef.h", "stdarg.h", "__stdarg_va_list.h", "__stdarg_va_arg.h", "__stdarg___gnuc_va_list.h",
                                            "__stdarg___va_copy.h", "__stdarg_va_copy.h", "__stdarg_header_macro.h", "stdint.h", "stdbool.h", "limits.h", "float.h",
                                            "vadefs.h", "iso646.h"} | {p.name for p in (resdirs[-1] / "include").glob("__stddef_*.h")}):
            if (resdirs[-1] / "include" / hname).exists():
                shutil.copy(resdirs[-1] / "include" / hname, res / hname)
        for cand in (llvm / "LICENSE.TXT", Path("/usr/share/licenses/llvm-libs/LICENSE.TXT"), Path("/usr/share/licenses/llvm/LICENSE.TXT"),
                     Path("/usr/share/licenses/clang/LICENSE.TXT"), Path("/usr/share/licenses/llvm-libs/LICENSE")):
            if cand.exists():
                shutil.copy(cand, stage / "licences/LICENSE-LLVM.txt")
                break
        else:
            die("no LLVM licence text found to ship with the bundled compiler")
        ver = subprocess.run(["strings", "-a", str(llvm / "bin/clang.exe")], stdout=subprocess.PIPE, text=True).stdout
        m = re.search(r"clang version (\d+\.\d+\.\d+)", ver)
        manifest = {
            "target": "windows-x86", "cc": "toolchain/bin/clang.exe", "cc_mode": "cl", "ld": "toolchain/bin/lld-link.exe", "link_cmd": "ld",
            "game_out": "swvgame.dll", "exe_name": "sakurawars5.exe", "clang_version": m.group(1) if m else "?",
            "objects_sha256": a.objects_sha256 or cross_hash,
        }

    # ---- common payload files
    manifest.update({
        "format": "1", "version": f"port {git_rev(PORT)} / decomp {git_rev(b.decomp)} / {time.strftime('%Y-%m-%d')}",
        "game_id": "SAKENS", "dol_sha1": DOL_SHA1, "retail_list_sha1": RETAIL_LIST_SHA1,
        "dol_size": str(DOL_SIZE), "assets_sha1": checked_assets_sha1(assets_inc, b.decomp, placeholder), "allow_modified_dol": "1",
        "objects_sha256_skip": ",".join(str(i) for i in asset_tus),
        "undub_dol_sha1": UNDUB_DOL_SHA1,
        "known_dol." + UNDUB_DOL_SHA1: "the undub's movie-subtitle patch (the PC game has the same routine and draws the subtitles when the data has them)",
        "verify_args": "--null --frames 600", "verify_marker": "Sound Group [0] is loaded.", "verify_timeout": "300",
    })
    finish_artifact(a, windows, work, stage, payload, name, manifest, game_def)


def main_reuse(a):
    """--reuse-payload: payload/ and licences/ of an earlier staged tree; the rest made new (developer runs, e.g.
    while the port's sources are being changed by someone else and the platform part should stay the tested one)"""
    windows = a.target == "windows"
    src = Path(a.reuse_payload).resolve()
    if not (src / "payload/manifest.txt").is_file():
        die(f"{src} is not a staged installer tree (no payload/manifest.txt)")
    work = Path(a.work or PORT / f"build-inst-{a.target}").resolve()
    name = f"SakuraWarsV-installer-{'windows-x86' if windows else 'linux-i686'}"
    stage = work / name
    if stage.resolve() == src:
        die("--reuse-payload must not be the staged tree this run writes (copy it elsewhere first)")
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    build_installer(a.target, work, stage, a.xwin)
    shutil.copytree(src / "payload", stage / "payload", ignore=shutil.ignore_patterns("undub"))
    shutil.copytree(src / "licences", stage / "licences",
                    ignore=shutil.ignore_patterns("LICENSE-Python.txt", "LICENSE-python-*", "NOTICE-*", "LICENSE-sakura-wars-v-wii-undub.txt"))
    manifest = {}
    for line in (src / "payload/manifest.txt").read_text().splitlines():
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            manifest[k] = v
    manifest.pop("python", None)
    manifest.pop("undub_patcher", None)
    ref = work / "ref-obj"
    objs = sorted(ref.glob("*.o" if not windows else "*.obj"))
    if len(objs) < 600:
        die(f"{ref}: the reference game objects of the earlier run are needed for the content check")
    game_def, _u, _t = defined_undefined(objs)
    log(f"reusing the payload of {src} ({manifest.get('version')}); game symbols for the content check from {len(objs)} reference objects")
    finish_artifact(a, windows, work, stage, stage / "payload", name, manifest, game_def)


# ---------------------------------------------------------------------------------------------------------
# The Linux installer as an AppImage (docs/installer.md, section 7): as the Sakura Wars 1 port's
# packaging/build_appimage.py, with its pinned appimagetool and runtime. package.py downloads nothing: the three
# files are given with --appimagetool, --appimage-runtime, --appimage-runtime-licence and checked here.

_release = None


def release_version_cached(a=None):
    global _release
    if _release is None:
        _release = release_version(a)
    return _release


def artifact_names(release):
    """the release's files: what the program is (the installer itself is 64-bit; the game it builds is 32-bit)"""
    return {"linux": f"SakuraWarsV-setup-{release}-x86_64.AppImage", "windows": f"SakuraWarsV-setup-{release}-windows-x64.exe",
            "windows_zip": f"SakuraWarsV-setup-{release}-windows-x64.zip"}


WIN_MANIFEST = """<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity type="win32" name="SakuraWarsVPCPort.{ident}" version="{v4}" processorArchitecture="x86"/>
  <description>{description}</description>
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">
    <security>
      <requestedPrivileges>
        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>
      </requestedPrivileges>
    </security>
  </trustInfo>
  <compatibility xmlns="urn:schemas-microsoft-com:compatibility.v1">
    <application>
      <supportedOS Id="{{8e0f7a12-bfb3-4fe8-b9a5-48fd50a15a9a}}"/>
    </application>
  </compatibility>
</assembly>
"""


def win_resource(work, ident, description, filename):
    """Version information, the icon (installer/win/app.ico, drawn by make_icon.py) and an application manifest
    (run as the user, never elevated) for one of the port's Windows programs, as a .res that lld-link takes like an
    object. A program that says what it is: Explorer shows it, and scanners judge an anonymous unsigned program
    harder. Link with /manifest:no (the manifest is the resource)."""
    import re
    release = release_version_cached()
    m = re.match(r"(\d+)\.(\d+)(?:\.(\d+))?", release)
    nums = [int(x or 0) for x in m.groups()] if m else [0, 0, 0]
    v4 = ".".join(str(n) for n in nums + [0])
    d = work / "winres" / ident
    d.mkdir(parents=True, exist_ok=True)
    shutil.copy(INST / "win/app.ico", d / "app.ico")
    (d / "app.manifest").write_text(WIN_MANIFEST.format(ident=ident, v4=v4, description=description), newline="\r\n")
    strings = {"CompanyName": "Sakura Wars V PC port project", "FileDescription": description, "FileVersion": release,
               "InternalName": ident, "LegalCopyright": "The port's own code: CC0 1.0. Contains nothing of the game.",
               "OriginalFilename": filename, "ProductName": "Sakura Wars V PC port", "ProductVersion": release}
    rc = ['1 ICON "app.ico"', '1 24 "app.manifest"', "1 VERSIONINFO", f"FILEVERSION {v4.replace('.', ',')}",
          f"PRODUCTVERSION {v4.replace('.', ',')}", "FILEFLAGSMASK 0x3fL", "FILEFLAGS 0x0L", "FILEOS 0x40004L", "FILETYPE 0x1L",
          "FILESUBTYPE 0x0L", "BEGIN", '  BLOCK "StringFileInfo"', "  BEGIN", '    BLOCK "040904b0"', "    BEGIN"]
    rc += [f'      VALUE "{k}", "{v}\\0"' for k, v in strings.items()]
    rc += ["    END", "  END", '  BLOCK "VarFileInfo"', "  BEGIN", '    VALUE "Translation", 0x409, 1200', "  END", "END", ""]
    (d / "app.rc").write_text("\n".join(rc))
    run(["llvm-rc", "/no-preprocess", "/fo", "app.res", "app.rc"], cwd=d)
    return d / "app.res"

APPIMAGETOOL = pins.FILES["appimagetool"]
APPIMAGE_RUNTIME = pins.FILES["appimage-runtime"]
APPIMAGE_RUNTIME_LICENCE = pins.FILES["appimage-runtime-licence"]
APPIMAGE_ID = "sakura-wars-v-installer"
APPRUN = """#!/bin/sh
# The Sakura Wars V PC port installer, packed as an AppImage (made by installer/package.py).
#   no arguments:      the installer's window (or, without a display, the command line's questions)
#   --gui [ARGS]:      the window, with ARGS for it (--selftest SCRIPT)
#   any other ARGS:    swv-install ARGS, the command line (--help lists them)
if [ -z "$APPDIR" ]; then
    APPDIR="$(dirname "$(readlink -f "$0")")"
    export APPDIR
fi
HERE="$APPDIR/opt/swv-installer"
# a common-key.txt / common-key.bin next to the AppImage file is taken like one next to swv-install
if [ -n "$APPIMAGE" ]; then
    SWV_KEY_DIR="$(dirname "$APPIMAGE")"
    SWV_INSTALLER_PROG="$(basename "$APPIMAGE")"
    export SWV_KEY_DIR SWV_INSTALLER_PROG
fi
if [ "$1" = "--gui" ]; then
    shift
    exec "$HERE/install-gui" "$@"
fi
if [ $# -eq 0 ] && { [ -n "$DISPLAY" ] || [ -n "$WAYLAND_DISPLAY" ]; }; then
    exec "$HERE/install-gui"
fi
exec "$HERE/swv-install" "$@"
"""
APPIMAGE_DESKTOP = f"""[Desktop Entry]
Type=Application
Name=Sakura Wars V (PC port): install
Comment=Builds the PC port of Sakura Wars: So Long, My Love from your own Wii disc image
Exec=AppRun
Icon={APPIMAGE_ID}
Categories=Game;
Terminal=false
"""


def draw_icon(path, size=256):
    """The installer's icon, drawn here (nothing of the game's): a white "V" on a deep blue rounded square with a
    ring of five pink petals."""
    import math
    import struct
    import zlib
    rows = []
    for y in range(size):
        row = bytearray([0])
        for x in range(size):
            u, v = (x + 0.5) / size, (y + 0.5) / size
            dx, dy = abs(u - 0.5) - 0.36, abs(v - 0.5) - 0.36
            corner = math.hypot(max(dx, 0), max(dy, 0)) - 0.10
            if corner > 0:
                row += b"\0\0\0\0"
                continue
            c = (int(0x1d + 0x20 * v), int(0x2b + 0x30 * v), int(0x5a + 0x40 * v))
            # the petals: five small discs on a ring
            px, py = u - 0.5, v - 0.5
            for k in range(5):
                a = -math.pi / 2 + k * 2 * math.pi / 5
                if math.hypot(px - 0.30 * math.cos(a), py - 0.30 * math.sin(a)) < 0.075:
                    c = (0xf4, 0xa6, 0xc4)
            # the "V": two strokes from the top corners to the bottom middle
            for sx in (0.30, 0.70):
                ax, ay, bx, by = sx, 0.26, 0.5, 0.76
                t = max(0.0, min(1.0, ((u - ax) * (bx - ax) + (v - ay) * (by - ay)) / ((bx - ax) ** 2 + (by - ay) ** 2)))
                if math.hypot(u - (ax + t * (bx - ax)), v - (ay + t * (by - ay))) < 0.055:
                    c = (0xff, 0xff, 0xff)
            row += bytes((*c, 255))
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def pinned(path, entry, option):
    name, url, want = entry
    if not path:
        die(f"{option} FILE is needed for the AppImage ({name}, from {url}; or --no-archive)")
    path = Path(path)
    got = sha256_file(path)
    if got != want:
        die(f"{path}: SHA-256 {got}, expected {want} ({url})")
    return path


def build_appimage(a, work, stage, img_name, game_def):
    """dist/SakuraWarsV-installer-x86_64.AppImage: the staged tree under opt/swv-installer of an AppDir, packed
    with appimagetool and the pinned runtime; every check runs again on the AppDir and on the unpacked result."""
    tool = pinned(a.appimagetool, APPIMAGETOOL, "--appimagetool")
    runtime = pinned(a.appimage_runtime, APPIMAGE_RUNTIME, "--appimage-runtime")
    pinned(a.appimage_runtime_licence, APPIMAGE_RUNTIME_LICENCE, "--appimage-runtime-licence")
    appdir = work / "AppDir"
    if appdir.exists():
        shutil.rmtree(appdir)
    (appdir / "opt").mkdir(parents=True)
    shutil.copytree(stage, appdir / "opt" / "swv-installer", symlinks=True)
    (appdir / "AppRun").write_text(APPRUN)
    (appdir / f"{APPIMAGE_ID}.desktop").write_text(APPIMAGE_DESKTOP)
    draw_icon(appdir / f"{APPIMAGE_ID}.png")
    (appdir / ".DirIcon").symlink_to(f"{APPIMAGE_ID}.png")
    for p in appdir.rglob("*"):   # open to every user, whatever the archives and the umask say
        if not p.is_symlink():
            p.chmod(0o755 if p.is_dir() or os.access(p, os.X_OK) or p.name == "AppRun" else 0o644)
    icon = {f"{APPIMAGE_ID}.png"}
    check_no_game_content(appdir, game_def, False, allowed=icon)
    check_no_common_key([appdir], work)
    check_no_build_paths(appdir)
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    img = out / img_name
    img.unlink(missing_ok=True)
    tool.chmod(0o755)
    # appimagetool runs extracted (no FUSE needed here); its copy goes into the work folder, not /tmp
    tmp = work / "appimage-tmp"
    tmp.mkdir(exist_ok=True)
    run([tool, "--appimage-extract-and-run", "--no-appstream", "--runtime-file", runtime, "--comp", "zstd",
         "--mksquashfs-opt", "-Xcompression-level", "--mksquashfs-opt", "19", appdir, img],
        env={**os.environ, "ARCH": "x86_64", "APPIMAGE_EXTRACT_AND_RUN": "1", "TMPDIR": str(tmp)})
    img.chmod(0o755)
    # what the file holds, unpacked by itself, checked again
    check = work / "appimage-check"
    if check.exists():
        shutil.rmtree(check)
    check.mkdir()
    run([img, "--appimage-extract"], cwd=check, capture=True)
    root = check / "squashfs-root"
    if not (root / "opt/swv-installer/payload/manifest.txt").is_file():
        die(f"{img.name} does not unpack to the expected tree")
    check_no_game_content(root, game_def, False, allowed=icon)
    check_no_common_key([root, img], work)
    check_no_build_paths(root)
    check_no_build_paths_file(img)
    r = subprocess.run([str(img), "--help"], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                       env={**os.environ, "APPIMAGE_EXTRACT_AND_RUN": "1", "TMPDIR": str(tmp)})
    if r.returncode != 0 or "swv-install" not in r.stdout:
        die(f"{img.name} --help does not run the installer:\n{r.stdout[-2000:]}")
    shutil.rmtree(check)
    shutil.rmtree(tmp)
    log(f"artifact: {img} ({img.stat().st_size / 1e6:.1f} MB; its unpacked contents passed the same checks; --help runs)")


# ---------------------------------------------------------------------------------------------------------
# The Windows installer as one program (docs/installer.md, "The Windows package: one program"): the launcher
# installer/win/setup_launcher.c, then every file of the staged folder compressed on its own (raw deflate, or stored
# when that is not smaller), then the index (per file: path, offset, sizes, flags, SHA-256), then a 128-byte trailer.
SFX_MAGIC = b"SWVSFX01"


def build_launcher(a, work):
    xwin = a.xwin
    inc = [f"/imsvc{xwin}/crt/include", f"/imsvc{xwin}/sdk/include/ucrt", f"/imsvc{xwin}/sdk/include/um", f"/imsvc{xwin}/sdk/include/shared"]
    lib = [f"/libpath:{xwin}/crt/lib/x86", f"/libpath:{xwin}/sdk/lib/um/x86", f"/libpath:{xwin}/sdk/lib/ucrt/x86"]
    objdir = work / "launcher-obj"
    objdir.mkdir(parents=True, exist_ok=True)
    run(["clang-cl", "--target=i686-pc-windows-msvc", "/nologo", "/O2", "/MT", "/W3", "/D_CRT_SECURE_NO_WARNINGS", "/DUNICODE", "/D_UNICODE",
         f"/clang:-ffile-prefix-map={PORT}=.", *inc, f"/Fo{objdir}/", "/c", INST / "win/setup_launcher.c", INST / "src/crypto.c"])
    exe = work / "setup_launcher.exe"
    res = win_resource(work, "setup", "Sakura Wars V PC port: installer", artifact_names(release_version_cached())["windows"])
    run(["lld-link", "/nologo", f"/out:{exe}", "/subsystem:console", "/machine:x86", "/Brepro", "/manifest:no", *lib, objdir / "setup_launcher.obj", res,
         objdir / "crypto.obj", "kernel32.lib", "user32.lib", "shell32.lib", "ole32.lib"])
    return exe


def build_sfx(launcher, stage, out):
    import struct
    import zlib
    files = sorted(p for p in stage.rglob("*") if p.is_file())

    def pack(p):
        raw = p.read_bytes()
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        comp = c.compress(raw) + c.flush()
        return (raw, comp, 0) if len(comp) < len(raw) else (raw, raw, 1)
    index = bytearray()
    total = 0
    with open(out, "wb") as f, concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as ex:
        f.write(Path(launcher).read_bytes())
        base = f.tell()
        for p, (raw, comp, flags) in zip(files, ex.map(pack, files)):
            rel = p.relative_to(stage).as_posix().encode("utf-8")
            off = f.tell() - base
            f.write(comp)
            index += struct.pack("<I", len(rel)) + rel + struct.pack("<QQQI", off, len(comp), len(raw), flags) + hashlib.sha256(raw).digest()
            total += len(raw)
        ioff = f.tell() - base
        f.write(index)
        trailer = SFX_MAGIC + struct.pack("<QQQQII", base, ioff, len(index), total, len(files), 1) + hashlib.sha256(index).digest()
        f.write(trailer.ljust(128, b"\0"))
    return len(files), total


def unpack_sfx(exe, dest):
    """what the launcher does, in Python: every file out of the program into dest, each checked by its SHA-256"""
    import struct
    import zlib
    data = Path(exe).read_bytes()
    t = data[-128:]
    if t[:8] != SFX_MAGIC:
        die(f"{exe}: no package trailer")
    base, ioff, isize, total, count, fmt = struct.unpack_from("<QQQQII", t, 8)
    index = data[base + ioff:base + ioff + isize]
    if hashlib.sha256(index).digest() != t[48:80]:
        die(f"{exe}: index SHA-256 mismatch")
    pos = 0
    for _ in range(count):
        (n,) = struct.unpack_from("<I", index, pos)
        rel = index[pos + 4:pos + 4 + n].decode("utf-8")
        off, csize, usize, flags = struct.unpack_from("<QQQI", index, pos + 4 + n)
        sha = index[pos + 4 + n + 28:pos + 4 + n + 60]
        pos += 4 + n + 60
        comp = data[base + off:base + off + csize]
        raw = comp if flags & 1 else zlib.decompress(comp, -15)
        if len(raw) != usize or hashlib.sha256(raw).digest() != sha:
            die(f"{exe}: {rel} does not unpack to its SHA-256")
        out = dest / rel
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(raw)
    return count, total


def build_windows_exe(a, work, stage, exe_name, game_def):
    """dist/SakuraWarsV-setup-VERSION-windows-x64.exe; every check runs again on what it unpacks to"""
    launcher = build_launcher(a, work)
    out = Path(a.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    exe = out / exe_name
    exe.unlink(missing_ok=True)
    t0 = time.time()
    n, total = build_sfx(launcher, stage, exe)
    log(f"one program: {n} files, {total / 1e6:.1f} MB packed into {exe.stat().st_size / 1e6:.1f} MB in {time.time() - t0:.0f} s")
    check = work / "sfx-check"
    if check.exists():
        shutil.rmtree(check)
    unpack_sfx(exe, check)
    a_files = sorted(p.relative_to(stage).as_posix() for p in stage.rglob("*") if p.is_file())
    b_files = sorted(p.relative_to(check).as_posix() for p in check.rglob("*") if p.is_file())
    if a_files != b_files:
        die(f"{exe.name} does not unpack to the staged folder")
    check_no_game_content(check, game_def, True)
    check_no_common_key([check, exe], work)
    check_no_build_paths(check)
    check_no_build_paths_file(exe)
    shutil.rmtree(check)
    log(f"artifact: {exe} ({exe.stat().st_size / 1e6:.1f} MB; its unpacked contents passed the same checks)")


def check_no_build_paths_file(path):
    """the home directory / user-name check on one file as it is (the checks of a folder look at what it unpacks to)"""
    data = Path(path).read_bytes()
    for what, rx in build_identity():
        if rx.search(data):
            die(f"{path} contains {what}")


def write_sha256sums(out):
    """dist/SHA256SUMS: the SHA-256 of every installer artifact in the folder (sha256sum format), published with a
    release so that a download can be checked"""
    out = Path(out)
    files = sorted(p for p in out.glob("SakuraWarsV-setup-*") if p.is_file())
    (out / "SHA256SUMS").write_text("".join(f"{sha256_file(p)}  {p.name}\n" for p in files))
    log(f"{out / 'SHA256SUMS'}: {', '.join(p.name for p in files)}")


def finish_artifact(a, windows, work, stage, payload, name, manifest, game_def):
    """the GUI, the lists, the README, the checks, the archive"""
    manifest["release"] = release_version_cached(a)
    names = artifact_names(manifest["release"])
    if not a.no_gui:
        manifest.update(stage_gui(stage, payload, a.target, a, work))
    if not windows and not a.no_archive:
        lic = pinned(a.appimage_runtime_licence, APPIMAGE_RUNTIME_LICENCE, "--appimage-runtime-licence")
        (stage / "licences" / "LICENSE-AppImage-runtime.txt").write_text(
            "The AppImage runtime (https://github.com/AppImage/type2-runtime, release 20251108) is the start of the file\n"
            f"{names['linux']}: it mounts (or unpacks) the rest and starts AppRun. Its licence, which also names what is\n"
            "linked into it:\n\n" + lic.read_text(errors="replace"))
    with open(payload / "manifest.txt", "w", newline="\n") as f:
        for k, v in manifest.items():
            f.write(f"{k}={v}\n")
    needs, how, inside = readme_parts(windows)
    if a.no_gui:
        how = how.split("\n\n")[-1] if not windows else how
    readme = README_INSTALLER.format(release=manifest["release"], target="Windows" if windows else "Linux", needs=needs, how=how, inside=inside,
                                     status=(" The Windows installer and game have been run under Wine and on one\nreal Windows PC "
                                             "(NVIDIA GPU; Vulkan and Direct3D 11)." if windows else
                                             " Linux: tested on one machine (Arch Linux)."),
                                     time=("Measured on the development machine (16 threads, NVMe): " +
                                           ("2 minutes in total under Wine (extraction 30 s, compiling\n64 s, test run 20 s)." if windows else
                                            "40 s in total (extraction 11 s, compiling 12 s, test run\n16 s).") + " Expect several minutes on a slower disk or CPU."))
    (stage / "README.txt").write_text(readme.replace("\n", "\r\n") if windows else readme)

    check_no_game_content(stage, game_def, windows)
    check_no_common_key([stage], work)
    check_no_build_paths(stage)
    tree_listing(stage)

    if not a.no_archive and not windows:
        build_appimage(a, work, stage, names["linux"], game_def)
    if not a.no_archive and windows:
        build_windows_exe(a, work, stage, names["windows"], game_def)
    if not a.no_archive and ((windows and a.zip) or (not windows and a.tarball)):
        out = Path(a.out)
        out.mkdir(parents=True, exist_ok=True)
        if windows:
            # the same folder as a plain .zip, for whoever prefers not to run a program that unpacks itself
            import zipfile
            arc = out / names["windows_zip"]
            if arc.exists():
                arc.unlink()
            with zipfile.ZipFile(arc, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
                for f in sorted(q for q in stage.rglob("*") if q.is_file()):
                    zi = zipfile.ZipInfo(f"{name}/{f.relative_to(stage).as_posix()}", date_time=(2026, 1, 1, 0, 0, 0))
                    zi.compress_type = zipfile.ZIP_DEFLATED
                    zi.external_attr = 0o644 << 16
                    with open(f, "rb") as src, z.open(zi, "w", force_zip64=True) as dst:
                        shutil.copyfileobj(src, dst, 1 << 22)
            check_no_build_paths_file(arc)
        else:
            arc = out / f"{name}.tar.xz"
            run(["tar", "-C", work, "--owner=0", "--group=0", "--numeric-owner", "-cJf", arc, name], env={**os.environ, "XZ_OPT": "-9 -T0"})
        check_no_common_key([arc], work)  # the packed file as well (the scan above is what sees inside it)
        log(f"artifact: {arc} ({arc.stat().st_size / 1e6:.1f} MB)")
    if not a.no_archive:
        write_sha256sums(a.out)
    log(f"staged tree: {stage}")


if __name__ == "__main__":
    main()
