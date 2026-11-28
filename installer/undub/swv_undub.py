#!/usr/bin/env python3
"""The undub, made from the player's PS2 discs straight into an installation's overlay folder.

    swv_undub.py --ps2-disc DISC2.iso [--jpn-disc JAPAN.iso] --base DEST/data/files --out DEST/data/undub-files
    swv_undub.py --ps2-disc DISC2.iso [--jpn-disc JAPAN.iso] [--base DEST/data/files] --check

swv-install runs this (swv-install --ps2-disc ...), with the Python bundled with the installer; it can also be run
by hand with any Python 3.8 or newer. Standard library only.

It does what the undub's own patcher (sakura-wars-v-wii-undub, patcher/apply_undub.py) does, with that patcher's
modules and its recipe (payload/undub/patcher: lib/*.py, recipe.json, patches/, copied from a pinned commit of
the undub repository when the installer is packaged; VERSION.txt names it), with three differences
(docs/installer.md, section 7):

  * the Wii-side inputs are the installed files of the US release (--base), not a tree that `wit extract` made;
    each one is checked by the recipe's SHA-1 before the long part starts;
  * the main.dol step is left out: the PC game has the undub's subtitle routine built in;
  * no ISO is packed: the files that differ from the installed US release are written to --out, and then the
    list swv-overlay.txt, in the format swv-install writes for an undub image (the game uses the folder only
    when that list is complete).

Every result is checked against the recipe's SHA-1 (the reference build's file). Re-running is safe: a file in
--out that already has its SHA-1 is kept; files of an older overlay that are no longer part of it are removed.
--porcelain prints one JSON object per line, as swv-install does. Exit codes: 0 done, 1 error, 3 cancelled.
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
OVERLAY_LIST = "swv-overlay.txt"
DISC2_BOOT = "SLUS_219.30"   # PS2 disc 2, Japanese voices
DISC1_BOOT = "SLUS_219.27"   # PS2 disc 1, English voices (not an input)
CHUNK = 1 << 22


class Fail(Exception):
    def __init__(self, code, text):
        super().__init__(text)
        self.code = code


class Cancelled(Exception):
    pass


# ---------------------------------------------------------------- output (same protocol as swv-install --porcelain)
class Out:
    def __init__(self, porcelain, log_path):
        self.porcelain = porcelain
        self.log = open(log_path, "a", encoding="utf-8") if log_path else None
        self.last = 0.0

    def emit(self, obj):
        sys.stdout.write(json.dumps(obj) + "\n")
        sys.stdout.flush()

    def say(self, text):
        if self.porcelain:
            self.emit({"t": "say", "text": text})
        else:
            print(text, flush=True)
        if self.log:
            self.log.write(text + "\n")
            self.log.flush()

    def progress(self, done, total, rate, eta, item, force=False):
        now = time.monotonic()
        if not force and now - self.last < 0.25:
            return
        self.last = now
        if self.porcelain:
            self.emit({"t": "progress", "id": "undub", "done": done, "total": total, "unit": "bytes", "rate": rate,
                       "eta": eta, "item": item})
        else:
            sys.stdout.write(f"\r  making the undub  {100.0 * done / max(total, 1):5.1f}%  {done / 1e6:6.0f} / {total / 1e6:.0f} MB"
                             f"  about {eta:4.0f} s left  {item.rsplit('/', 1)[-1][:24]:24}")
            sys.stdout.flush()

    def end_progress(self):
        if not self.porcelain:
            sys.stdout.write("\n")

    def error(self, code, text):
        if self.porcelain:
            self.emit({"t": "error", "code": code, "text": text})
        else:
            print(f"\nERROR: {text}", flush=True)
        if self.log:
            self.log.write(f"\nERROR: {text}\n")
            self.log.flush()


def sha1_bytes(b):
    return hashlib.sha1(b).hexdigest()


def sha1_file(path):
    h = hashlib.sha1()
    with open(path, "rb") as f:
        for c in iter(lambda: f.read(CHUNK), b""):
            h.update(c)
    return h.hexdigest()


def same_file(path, data):
    """path holds exactly data"""
    try:
        if os.path.getsize(path) != len(data):
            return False
        with open(path, "rb") as f:
            return f.read() == data
    except OSError:
        return False


# ---------------------------------------------------------------- the discs
def load_patcher(patcher):
    lib = os.path.join(patcher, "lib")
    if not os.path.isfile(os.path.join(patcher, "recipe.json")):
        raise Fail("undub", f"the undub patcher is missing ({patcher}): this installer cannot make the undub")
    if lib not in sys.path:
        sys.path.insert(0, lib)
    with open(os.path.join(patcher, "recipe.json"), encoding="utf-8") as f:
        return json.load(f)


def disc2_index(iso, recipe):
    """{NAME: (offset, size)} of the PS2 disc 2's CRI ROFS volumes (as apply_undub.JpDisc)"""
    import rofs
    if not os.path.isfile(iso):
        raise Fail("undub", f"the PS2 disc image {iso} does not exist")
    boot = rofs.boot_id(iso)
    if boot == DISC1_BOOT:
        raise Fail("undub", f"{iso} is PS2 disc 1 (English voices, {DISC1_BOOT}). The undub is made from disc 2, "
                            f"\"Japanese Voice Over\" ({DISC2_BOOT}).")
    idx = {}
    try:
        for sec in recipe["jp_cvm_sectors"]:
            for p, o, z in rofs.Rofs(iso, sec).listing():
                idx.setdefault(p.strip("/").upper(), (o, z))
    except Exception:
        raise Fail("undub", f"{iso} does not look like the PS2 disc 2, \"Japanese Voice Over\" ({DISC2_BOOT}), as an ISO"
                            + (f" (its boot file is {boot})" if boot else "") +
                            ". It must be the complete two-layer image (about 7.7 GB).") from None
    return idx, boot


def jpn_index(iso, spec):
    """{NAME: (offset, size)} of the Japanese release's volume (as apply_undub.JpnRelease)"""
    import rofs
    if not os.path.isfile(iso):
        raise Fail("undub", f"the Japanese release's image {iso} does not exist")
    boot = rofs.boot_id(iso)
    try:
        o, _z = rofs.iso_root(iso)[spec["cvm"]]
        idx = {p.strip("/").upper(): (fo, fz) for p, fo, fz in rofs.Rofs(iso, o // 2048).listing()}
    except Exception:
        raise Fail("undub", f"{iso} does not look like the Japanese PS2 release ({spec['boot_id']}) as an ISO"
                            + (f"; its boot file is {boot}" if boot else "") +
                            ". Leave it out to make the undub without it (mv3320 keeps the Wii's sound track).") from None
    return idx, boot


def read_at(iso, idx, name, what):
    name = name.upper()
    if name not in idx:
        raise Fail("undub", f"{name} is missing on the {what}")
    o, z = idx[name]
    with open(iso, "rb") as f:
        f.seek(o)
        return f.read(z)


# ---------------------------------------------------------------- one step (runs in a worker process)
W = {}


def worker_init(ps2, idx, jpn, jidx, base, out, patcher):
    W.update(ps2=ps2, idx=idx, jpn=jpn, jidx=jidx, base=base, out=out)
    lib = os.path.join(patcher, "lib")
    if lib not in sys.path:
        sys.path.insert(0, lib)


def base_path(rel):
    return os.path.join(W["base"], *rel.split("/"))


def out_path(rel):
    return os.path.join(W["out"], *rel.split("/"))


def audio_swap(wii_b, jp_b):
    import sfd
    ja = sfd.demux(jp_b)[0xC0]
    out = bytearray(wii_b)
    pos = 0
    for _, sid, po, pl in sfd.packets(wii_b):
        if sid == 0xC0:
            out[po:po + pl] = ja[pos:pos + pl]
            pos += pl
    if pos != len(ja):
        raise Fail("undub", "movie audio swap length mismatch")
    return bytes(out)


def build_bytes(st):
    """the result of a step held in memory (every kind but afs), as apply_undub.py makes it"""
    import sfc
    import sfd
    import vcdiff
    rel, kind = st["rel"], st["kind"]
    jp = lambda: read_at(W["ps2"], W["idx"], st["jp"], "PS2 disc 2")
    if kind == "jp":
        return jp()
    if kind == "merged":
        with open(base_path(rel), "rb") as f:
            wb = f.read()
        jb = jp()
        if sha1_bytes(wb) != st["wii_sha1"]:
            raise Fail("undub", f"{rel}: the installed file is not the US release's (a modified or other installation?)")
        if sha1_bytes(jb) != st["jp_sha1"]:
            raise Fail("undub", f"{st['jp']}: the file on the PS2 disc differs (is it disc 2, Japanese voices, a complete rip?)")
        with open(os.path.join(W["patcher"], st["patch"]), "rb") as f:
            patch = f.read()
        return vcdiff.decode(wb + jb, patch)
    if kind == "movie_jp":
        return sfc.decrypt(jp())
    if kind == "movie_swap":
        with open(base_path(rel), "rb") as f:
            wb = f.read()
        return audio_swap(wb, sfc.decrypt(jp()))
    if kind == "movie_jpn_audio":
        with open(base_path(rel), "rb") as f:
            wb = f.read()
        if sha1_bytes(wb) != st["wii_sha1"]:
            raise Fail("undub", f"{rel}: the installed file is not the US release's")
        jb = read_at(W["jpn"], W["jidx"], st["jpn"], "Japanese release")
        return sfd.replace_audio(wb, sfc.decrypt(jb))
    raise Fail("undub", f"unknown step kind {kind} in the recipe")


def build_afs(st, dest):
    """a voice archive: the Japanese entries with the Wii's own where the recipe keeps them, streamed to dest"""
    import afs
    rel = st["rel"]
    with open(base_path(rel), "rb") as wf, open(W["ps2"], "rb") as jf:
        w = afs.Afs(wf)
        o, _z = W["idx"][st["jp"].upper()]
        jf.seek(o)
        j = afs.Afs(jf)
        if j.n != w.n:
            raise Fail("undub", f"{rel}: the voice archive on the PS2 disc has another number of entries")
        keep = set(st["keep_wii"])
        payloads = [(w.f, w.base + w.ents[i][0], w.ents[i][1]) if i in keep else (j.f, j.base + j.ents[i][0], j.ents[i][1])
                    for i in range(w.n)]
        with open(dest, "wb") as f:
            afs.write(f, w.first_off, payloads, w.names)


def do_step(st):
    """Makes one file. Returns (rel, what, size): what = 'same' (equals the installed US file: not part of the
    overlay), 'kept' (in the overlay already, with its SHA-1), 'written'."""
    rel, want = st["rel"], st["sha1"]
    base, out = base_path(rel), out_path(rel)
    size = st.get("size", 0)
    # the installed US file is the result already: not part of the overlay
    if os.path.isfile(base) and (not size or os.path.getsize(base) == size) and sha1_file(base) == want:
        if os.path.exists(out):
            os.remove(out)
        return rel, "same", size
    if os.path.isfile(out) and (not size or os.path.getsize(out) == size) and sha1_file(out) == want:
        return rel, "kept", size
    os.makedirs(os.path.dirname(out), exist_ok=True)
    part = out + ".part"
    if st["kind"] == "afs":
        build_afs(st, part)
        got = sha1_file(part)
    else:
        data = build_bytes(st)
        got = sha1_bytes(data)
        if got == want:
            with open(part, "wb") as f:
                f.write(data)
    if got != want:
        if os.path.exists(part):
            os.remove(part)
        raise Fail("undub", f"{rel}: the result does not match the undub's reference (a wrong or modified disc?)")
    os.replace(part, out)
    return rel, "written", os.path.getsize(out)


def run_step(st):
    try:
        return do_step(st)
    except Fail as e:
        return st["rel"], "error", str(e)
    except (OSError, ValueError, KeyError, AssertionError) as e:
        return st["rel"], "error", f"{st['rel']}: {type(e).__name__}: {e}"


# ---------------------------------------------------------------- the checks before the long part
def check(a, recipe, out):
    idx, boot = disc2_index(a.ps2_disc, recipe)
    steps = [s for s in recipe["steps"] if s["kind"] != "dol"]
    missing = sorted({s["jp"].upper() for s in steps if "jp" in s and s["jp"].upper() not in idx})
    if missing:
        raise Fail("undub", f"{a.ps2_disc}: {len(missing)} files the undub needs are not on this disc (e.g. {missing[0]}): "
                            f"it is not the PS2 disc 2, \"Japanese Voice Over\" ({DISC2_BOOT})")
    # a sample of the small files whose SHA-1 the recipe has (the rest is checked as it is read)
    sample = sorted((s for s in steps if s["kind"] == "merged"), key=lambda s: idx[s["jp"].upper()][1])[:24]
    for s in sample:
        if sha1_bytes(read_at(a.ps2_disc, idx, s["jp"], "PS2 disc 2")) != s["jp_sha1"]:
            raise Fail("undub", f"{a.ps2_disc}: {s['jp']} differs from the PS2 disc 2 the undub was made from "
                                "(another edition, or a modified or incomplete rip)")
    out.say(f"  PS2 disc 2: {a.ps2_disc} ({boot or 'boot file not found'}; {len(idx)} files; the files checked match)")
    jidx = None
    spec = recipe["jpn_disc"]
    if a.jpn_disc:
        jidx, jboot = jpn_index(a.jpn_disc, spec)
        for st in spec["steps"]:
            if sha1_bytes(read_at(a.jpn_disc, jidx, st["jpn"], "Japanese release")) != st["jpn_sha1"]:
                raise Fail("undub", f"{a.jpn_disc}: {st['jpn']} differs from the Japanese release {spec['boot_id']} "
                                    "(another edition, or a modified or incomplete rip). Leave it out to make the undub without it.")
        out.say(f"  Japanese release: {a.jpn_disc} ({jboot or 'boot file not found'}"
                + ("" if jboot == spec["boot_id"] else f", expected {spec['boot_id']}; its file matches all the same")
                + "): movie mv3320 gets its Japanese sound track")
    else:
        out.say("  no Japanese release given: movie mv3320 keeps the Wii's sound track (the undub's two-disc variant)")
    if a.base:
        bad, absent = [], []
        for s in steps + (spec["steps"] if a.jpn_disc else []):
            p = os.path.join(a.base, *s["rel"].split("/"))
            if not os.path.isfile(p):
                absent.append(s["rel"])
            elif "wii_sha1" in s and sha1_file(p) != s["wii_sha1"]:
                bad.append(s["rel"])
        if absent or bad:
            raise Fail("undub", f"the installed game data in {a.base} is not the US Wii release's: "
                                + (f"{len(absent)} files are missing (e.g. {absent[0]})" if absent else "")
                                + ("; " if absent and bad else "")
                                + (f"{len(bad)} files differ (e.g. {bad[0]})" if bad else "")
                                + ". Repair the installation with the US disc image first.")
        out.say(f"  installed US files: the {sum('wii_sha1' in s for s in steps)} the undub merges with are the US release's")
    return idx, jidx


# ---------------------------------------------------------------- main
def main():
    ap = argparse.ArgumentParser(description="Make the undub from the PS2 discs into an installation's overlay folder.")
    ap.add_argument("--ps2-disc", required=True, help="PS2 disc 2, Japanese Voice Over (SLUS-21930), as an ISO")
    ap.add_argument("--jpn-disc", help="optional: the Japanese PS2 release (SLPM-67009), for the Japanese sound of mv3320")
    ap.add_argument("--base", help="the installed US release's data folder (DEST/data/files)")
    ap.add_argument("--out", help="the overlay folder to write (DEST/data/undub-files)")
    ap.add_argument("--check", action="store_true", help="only check the discs (and --base)")
    ap.add_argument("--patcher", default=os.path.join(HERE, "patcher"), help="the undub patcher's folder (lib/, recipe.json, patches/)")
    ap.add_argument("--jobs", type=int, default=0)
    ap.add_argument("--porcelain", action="store_true")
    ap.add_argument("--cancel-file")
    ap.add_argument("--log")
    a = ap.parse_args()
    out = Out(a.porcelain, a.log)
    try:
        return run(a, out)
    except Cancelled:
        if out.log:
            out.log.write("\ncancelled (the next run continues from here)\n")
        if a.porcelain:
            out.emit({"t": "cancelled"})
        else:
            print("\nCancelled. Run the installer again to continue from here.", flush=True)
        return 3
    except Fail as e:
        out.error(e.code, str(e))
        return 1
    except OSError as e:
        out.error("write" if e.errno in (28, 30, 13) else "undub", f"{type(e).__name__}: {e}")
        return 1


def run(a, out):
    patcher = os.path.abspath(a.patcher)
    recipe = load_patcher(patcher)
    ver = os.path.join(patcher, "VERSION.txt")
    if os.path.isfile(ver) and not a.check:
        with open(ver, encoding="utf-8") as f:
            out.say("  undub patcher: " + f.read().strip().splitlines()[0])
    idx, jidx = check(a, recipe, out)
    if a.check:
        return 0
    if not a.base or not a.out:
        raise Fail("usage", "--base and --out are needed to make the undub")
    base, dest = os.path.abspath(a.base), os.path.abspath(a.out)
    steps = [s for s in recipe["steps"] if s["kind"] != "dol"] + (recipe["jpn_disc"]["steps"] if a.jpn_disc else [])
    os.makedirs(dest, exist_ok=True)
    lst = os.path.join(dest, OVERLAY_LIST)
    if os.path.exists(lst):   # taken away first: an interrupted run leaves an overlay the game does not use
        os.remove(lst)
    total = sum(s.get("size", 0) for s in steps)
    jobs = a.jobs if a.jobs > 0 else max(1, min(os.cpu_count() or 2, 4))
    out.say(f"  {len(steps)} files to make from the discs ({total / 1e9:.2f} GB), {jobs} at a time; each is checked "
            "against the undub's reference")
    t0 = time.monotonic()
    done_bytes, results = 0, {}
    # big files first, so that the pool is not left waiting for one at the end
    order = sorted(steps, key=lambda s: -s.get("size", 0))
    cancel = lambda: a.cancel_file and os.path.exists(a.cancel_file)
    with concurrent.futures.ProcessPoolExecutor(max_workers=jobs, initializer=worker_init,
                                                initargs=(os.path.abspath(a.ps2_disc), idx, a.jpn_disc and os.path.abspath(a.jpn_disc),
                                                          jidx, base, dest, patcher)) as ex:
        W["patcher"] = patcher
        futs = {ex.submit(run_step_p, s, patcher): s for s in order}
        pending = set(futs)
        while pending:
            finished, pending = concurrent.futures.wait(pending, timeout=0.3, return_when=concurrent.futures.FIRST_COMPLETED)
            if cancel():
                for p in list(getattr(ex, "_processes", {}).values()):
                    p.terminate()
                ex.shutdown(wait=False, cancel_futures=True)
                raise Cancelled
            for f in finished:
                st = futs[f]
                rel, what, info = f.result()
                if what == "error":
                    for p in list(getattr(ex, "_processes", {}).values()):
                        p.terminate()
                    ex.shutdown(wait=False, cancel_futures=True)
                    raise Fail("undub", info)
                results[rel] = (what, info)
                done_bytes += st.get("size", 0)
            el = time.monotonic() - t0
            rate = done_bytes / el if el > 0 else 0
            last = futs[next(iter(finished))]["rel"] if finished else ""
            out.progress(done_bytes, total, rate, (total - done_bytes) / rate if rate > 0 else -1, last)
    out.progress(total, total, 0, 0, "", force=True)
    out.end_progress()
    differ = sorted(rel for rel, (what, _i) in results.items() if what != "same")
    written = sum(1 for what, _i in results.values() if what == "written")
    # files of an earlier overlay that are not part of this one: the game takes every file it finds there
    keep = set(differ)
    removed = 0
    for root, _dirs, files in os.walk(dest):
        for name in files:
            p = os.path.join(root, name)
            rel = os.path.relpath(p, dest).replace(os.sep, "/")
            if rel in (OVERLAY_LIST, OVERLAY_LIST + ".part") or rel in keep:
                continue
            os.remove(p)
            removed += 1
    for root, dirs, files in os.walk(dest, topdown=False):
        if root != dest and not os.listdir(root):
            os.rmdir(root)
    # the list, written last; sizes checked from disk
    lines = ["# Sakura Wars V PC port: files of the undub version that differ from the installed us data.",
             "# Written by swv_undub.py (the undub made from the PS2 discs); the game uses this folder only if every",
             "# file listed is present.", "version=undub", "base=us"]
    nbytes = 0
    for rel in differ:
        size = os.path.getsize(os.path.join(dest, *rel.split("/")))
        if results[rel][1] and size != results[rel][1]:
            raise Fail("undub", f"{rel} has the wrong size")
        lines.append(f"F {size} {rel}")
        nbytes += size
    lines.append(f"complete={len(differ)}")
    with open(lst + ".part", "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    os.replace(lst + ".part", lst)
    out.say(f"  the undub: {len(differ)} files that differ from the US release, {nbytes / 1e9:.2f} GB, in {dest} "
            f"({written} written now, {len(differ) - written} were there already, {len(steps) - len(differ)} equal the US files; "
            f"{time.monotonic() - t0:.0f} s{'; files of an older overlay removed' if removed else ''})")
    return 0


def run_step_p(st, patcher):
    W["patcher"] = patcher
    return run_step(st)


if __name__ == "__main__":
    sys.exit(main())
