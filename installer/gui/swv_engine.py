"""The GUI's side of swv-install: runs it with --porcelain and hands its JSON lines to the window.

The engine (installer/src, `swv-install`) does all the work: reading and decrypting the disc, extracting, the
undub (through payload/undub/swv_undub.py), compiling, linking, the test run. This module only starts it and
reads what it says (docs/installer.md, section 7, "The protocol"). Standard library only.

The Wii common key, when it is typed into the window, is written into the engine's standard input
(--common-key-stdin) and nowhere else: not into an argument, a file, the environment or a log.
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
from pathlib import Path

WINDOWS = os.name == "nt"
HERE = Path(__file__).resolve().parent
# in the release folder: gui/ next to swv-install(.exe), payload/ and licences/
ROOT = HERE.parent
EXE = "swv-install.exe" if WINDOWS else "swv-install"


class Engine:
    def __init__(self, exe=None, payload=None):
        self.exe = Path(exe) if exe else ROOT / EXE
        self.payload = Path(payload) if payload else None

    def available(self):
        return self.exe.is_file()

    def release(self):
        """the installer's release (release= in the payload's manifest.txt), "" if it does not say"""
        manifest = (self.payload or self.exe.parent / "payload") / "manifest.txt"
        try:
            for line in manifest.read_text(encoding="utf-8", errors="replace").splitlines():
                if line.startswith("release="):
                    return line[8:].strip()
        except OSError:
            pass
        return ""

    def command(self, args):
        cmd = [str(self.exe)]
        if self.payload:
            cmd += ["--payload", str(self.payload)]
        return cmd + ["--porcelain"] + [str(a) for a in args]

    def start(self, args, key=None, on_event=None, on_exit=None):
        """Runs the engine; on_event(obj) for every line (on a reader thread), on_exit(code) at the end.
        Returns the Popen. key: the 32 hex digits, written to stdin (with --common-key-stdin in args)."""
        flags = 0x08000000 if WINDOWS else 0   # CREATE_NO_WINDOW: no console window for the engine and its compilers
        p = subprocess.Popen(self.command(args), stdin=subprocess.PIPE if key is not None else subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT, creationflags=flags)
        if key is not None:
            try:
                p.stdin.write((key + "\n").encode("ascii", "replace"))
                p.stdin.close()
            except OSError:
                pass

        def read():
            for raw in p.stdout:
                line = raw.decode("utf-8", "replace").rstrip("\r\n")
                if not line:
                    continue
                try:
                    obj = json.loads(line)
                    if not isinstance(obj, dict):
                        raise ValueError
                except ValueError:
                    obj = {"t": "say", "text": line}   # (a child's stray output: shown as it is)
                if on_event:
                    on_event(obj)
            code = p.wait()
            if on_exit:
                on_exit(code)
        threading.Thread(target=read, daemon=True).start()
        return p

    def run(self, args, key=None):
        """Runs to the end; returns (exit code, [events])."""
        events, done = [], threading.Event()
        result = {}
        self.start(args, key, events.append, lambda c: (result.setdefault("code", c), done.set()))
        done.wait()
        return result["code"], events


def first(events, kind):
    return next((e for e in events if e.get("t") == kind), None)


def errors(events):
    return [e for e in events if e.get("t") == "error"]


def error_text(events, fallback="The installer program stopped without saying why."):
    errs = errors(events)
    text = "\n".join(e.get("text", "") for e in errs) if errs else fallback
    # where the key came from, in the window's words (the window passes it on standard input)
    return text.replace("the key given on standard input", "the key you typed")


class CancelFile:
    """The file whose existence tells the engine to stop (--cancel-file)."""

    def __init__(self):
        self.dir = Path(tempfile.mkdtemp(prefix="swv-gui-"))
        self.path = self.dir / "cancel"

    def set(self):
        self.path.write_text("cancel\n")

    def clear(self):
        try:
            self.path.unlink()
        except FileNotFoundError:
            pass

    def remove(self):
        shutil.rmtree(self.dir, ignore_errors=True)


# ---------------------------------------------------------------- shortcuts (start menu / applications menu)
SHORTCUT_NAME = "Sakura Wars V (PC port)"


def shortcut_path():
    if WINDOWS:
        base = os.environ.get("APPDATA") or str(Path.home())
        return Path(base) / "Microsoft" / "Windows" / "Start Menu" / "Programs" / (SHORTCUT_NAME + ".lnk")
    base = os.environ.get("XDG_DATA_HOME") or str(Path.home() / ".local" / "share")
    return Path(base) / "applications" / "sakura-wars-v-pc-port.desktop"


def make_shortcut(dest, exe):
    """A start-menu entry for the installed game. Returns its path. Recorded in DEST/.swv-install/shortcuts.txt,
    so that uninstalling removes it as well."""
    dest, exe = Path(dest), Path(exe)
    path = shortcut_path()
    path.parent.mkdir(parents=True, exist_ok=True)
    if WINDOWS:
        path.write_bytes(windows_lnk(str(exe), str(dest), "Sakura Wars V: So Long, My Love (PC port)"))
    else:
        def q(s):   # Exec quoting of the Desktop Entry Specification
            return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("`", "\\`").replace("$", "\\$") + '"'
        path.write_text("[Desktop Entry]\nType=Application\nName=" + SHORTCUT_NAME + "\n"
                        "Comment=Sakura Wars: So Long, My Love, built from your own disc\n"
                        f"Exec={q(str(exe))}\nPath={dest}\nIcon=applications-games\nTerminal=false\nCategories=Game;\n",
                        encoding="utf-8")
        path.chmod(0o755)
    state = dest / ".swv-install"
    state.mkdir(exist_ok=True)
    (state / "shortcuts.txt").write_text(str(path) + "\n", encoding="utf-8")
    return path


def remove_shortcuts(dest):
    removed = []
    rec = Path(dest) / ".swv-install" / "shortcuts.txt"
    try:
        names = rec.read_text(encoding="utf-8").splitlines()
    except OSError:
        names = []
    for name in names:
        p = Path(name.strip())
        if p.name and p.is_file() and p.suffix in (".lnk", ".desktop"):
            p.unlink()
            removed.append(p)
    return removed


def windows_lnk(target, workdir, description):
    """A Windows shell link (.lnk, [MS-SHLLINK]) to a local program: header, LinkInfo with the local path, and
    the description and working directory as StringData. Enough for Explorer and the start menu to start it."""
    import struct
    flags = 0x02 | 0x04 | 0x10 | 0x80   # HasLinkInfo, HasName, HasWorkingDir, IsUnicode
    header = struct.pack("<I16sIIQQQIIIHH8s", 0x4C, bytes.fromhex("0114020000000000c000000000000046"), flags,
                         0x20, 0, 0, 0, 0, 0, 1, 0, 0, b"\0" * 8)
    header = header[:0x4C]
    local = target.encode("mbcs" if WINDOWS else "latin-1", "replace") + b"\0"   # (the Unicode path follows)
    unicode_local = target.encode("utf-16-le") + b"\0\0"
    volume = struct.pack("<IIII", 0x11, 3, 0, 0x10) + b"\0"   # VolumeID: fixed drive, no serial, empty label
    info_header = 0x24
    vol_off = info_header
    local_off = vol_off + len(volume)
    suffix_off = local_off + len(local)
    uni_local_off = suffix_off + 1
    uni_suffix_off = uni_local_off + len(unicode_local)
    size = uni_suffix_off + 2
    info = struct.pack("<IIIIIIIII", size, info_header, 0x1, vol_off, local_off, 0, suffix_off, uni_local_off,
                       uni_suffix_off) + volume + local + b"\0" + unicode_local + b"\0\0"

    def sdata(s):
        return struct.pack("<H", len(s)) + s.encode("utf-16-le")
    return header + info + sdata(description) + sdata(workdir) + b"\0\0\0\0"


def open_folder(path):
    if WINDOWS:
        os.startfile(str(path))   # noqa
    elif sys.platform == "darwin":
        subprocess.Popen(["open", str(path)])
    else:
        subprocess.Popen(["xdg-open", str(path)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def start_game(dest, exe):
    flags = 0x00000008 if WINDOWS else 0   # DETACHED_PROCESS
    kw = {"creationflags": flags} if WINDOWS else {"start_new_session": True}
    return subprocess.Popen([str(exe)], cwd=str(dest), stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL, **kw)
