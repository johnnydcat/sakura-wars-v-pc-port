#!/usr/bin/env python3
"""The installer in windows: a wizard around swv-install (docs/installer.md, section 7).

    install-gui                       (Linux, in the unpacked installer folder)
    SakuraWarsV-setup.cmd             (Windows, the .zip)
    python3 installer/gui/swv_install_gui.py --engine PATH/swv-install [--payload DIR]   (development)

Steps: Checks -> Task -> Game disc -> Undub -> Wii common key -> Destination -> Summary -> Install -> Done. Steps
that do not apply to the chosen task are greyed out and skipped. The work is done by swv-install, run with
--porcelain (swv_engine.py); this window shows what it says. The undub can be installed with the game, or later
into an installation: from an undub image, or made from the PS2 discs (swv-install --ps2-disc, which runs
payload/undub/swv_undub.py).

The Wii common key typed into the key page stays in this process's memory and goes to swv-install through its
standard input only. Standard library only (tkinter).

--selftest SCRIPT runs a Python script against the window, for automatic tests: the script gets `app` (this
window) and `t` (a driver: t.do(fn) runs fn on the window's thread and returns its result, t.wait(cond) waits
until cond() is true, t.shot(name) takes a screenshot of the window, t.log(text)).
"""
import argparse
import os
import platform
import queue
import shutil
import sys
import threading
import time
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

sys.path.insert(0, str(Path(__file__).resolve().parent))
import swv_engine as eng  # noqa: E402

STEPS = ("Checks", "Task", "Game disc", "Undub", "Wii common key", "Destination", "Summary", "Install", "Done")
CHECKS, TASK, DISC, UNDUB, KEY, DEST, SUMMARY, INSTALL, DONE = range(len(STEPS))
OK, BAD, NOTE = "OK", "No", "-"
WRAP = 560
IMAGES = (("Wii disc images", "*.wbfs *.iso *.ciso *.wbf1"), ("All files", "*.*"))
PS2_IMAGES = (("PS2 disc images", "*.iso"), ("All files", "*.*"))
CONVERT = (".rvz", ".wia", ".gcz", ".nkit", ".gcm", ".7z", ".zip", ".rar")
GB = 1e9
NEED_BASE, NEED_UNDUB = 6.7 * GB, 4.3 * GB
EXE = "sakurawars5.exe" if eng.WINDOWS else "sakurawars5"
TASKS = (
    ("new", "New installation",
     "Builds the game from your US Wii disc image into a new folder, with the undub if you want it."),
    ("add", "Add the other version to an installation",
     "Adds the undub to an installation of the US release (from an undub image, or made from your PS2 discs), or "
     "the US release to an undub installation. The game is not built again."),
    ("remove", "Remove the second version",
     "Deletes the undub (or the US release added to an undub installation) and keeps the rest."),
    ("repair", "Repair or update an installation",
     "Checks the game data against your disc image and builds the game again: after a new version of this "
     "installer, or when something is damaged. Data that is there and complete is kept."),
    ("uninstall", "Uninstall",
     "An installation is one folder: uninstalling is deleting it (its settings file with it). Saves are kept elsewhere."),
)


def gb(n):
    return f"{n / GB:.1f} GB"


def free_space(path):
    p = Path(path).expanduser()
    while not p.exists() and p.parent != p:
        p = p.parent
    try:
        return shutil.disk_usage(p).free
    except OSError:
        return -1


def is_iso9660(path):
    """a CD/DVD image with an ISO 9660 volume descriptor (a PS2 disc, for example), which a Wii disc never has"""
    try:
        with open(path, "rb") as f:
            f.seek(0x8001)
            return f.read(5) == b"CD001"
    except OSError:
        return False


def default_dest():
    if eng.WINDOWS:
        base = os.environ.get("LOCALAPPDATA") or str(Path.home())
        return str(Path(base) / "SakuraWarsV")
    return str(Path.home() / "Games" / "SakuraWarsV")


def user_dir():
    """The game's one per-user folder (docs/options.md, "Where the game keeps things"): save/, config/, cache/,
    logs/ in it. As the game finds it: SWV_USER_DIR, else %APPDATA%\\SakuraWarsV or $XDG_DATA_HOME/SakuraWarsV
    (~/.local/share/SakuraWarsV)."""
    if os.environ.get("SWV_USER_DIR"):
        return os.environ["SWV_USER_DIR"]
    if eng.WINDOWS:
        return str(Path(os.environ.get("APPDATA") or Path.home()) / "SakuraWarsV")
    return str(Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share") / "SakuraWarsV")


def save_dir():
    """Where the game's saves are (SWV_SAVE_DIR, else the save sub-folder of the per-user folder)."""
    return os.environ.get("SWV_SAVE_DIR") or str(Path(user_dir()) / "save")


HINTS = {
    "no-key": "Give the Wii common key on the key page (paste it, or choose a key file).",
    "bad-key": "Check the key for a wrong or swapped digit, or choose the right key file.",
    "not-image": "Choose a dump of the disc as .iso, .wbfs or .ciso. Other formats (.rvz, .wia, .gcz) can be converted "
                 "with Dolphin: right-click the game > Convert File... > Format: ISO.",
    "wrong-game": "Only the US release of \"Sakura Wars: So Long, My Love\" for the Wii (game ID SAKENS) can be used.",
    "modified-dol": "This image's program is not the US release's. Use a clean dump of the US disc.",
    "two-images": "Give one image of the US release and one undub image (or the undub made from the PS2 discs).",
    "no-space": "Free some space, or go back and choose a folder on another drive.",
    "tools": "Install what the Checks page lists (the package names are there), then run the installer again.",
    "compile": "This should not happen with an unmodified installer. Please report it at https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues, "
               "with install.log from the folder.",
    "link": "This should not happen with an unmodified installer. Please report it at https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues, "
            "with install.log from the folder.",
    "verify": "The game was built but did not start here. The README in the folder names what it needs (a 32-bit "
              "Vulkan driver and the 32-bit libraries on Linux, a GPU with Vulkan or Direct3D 12/11 on Windows).",
    "write": "The folder could not be written (is the disk full, or the folder read-only?). Free space or choose "
             "another folder, then install again: what was written is kept.",
    "undub": "Check that the PS2 image is disc 2 \"Japanese Voice Over\" (SLUS-21930), complete (about 7.7 GB), and "
             "the optional Japanese disc SLPM-67009. The game itself is not affected; install again to continue.",
    "not-installed": "Choose the folder of an installation (the one with sakurawars5.ini), or make a new installation.",
}


class App(tk.Tk):
    def __init__(self, engine):
        super().__init__()
        self.engine = engine
        release = engine.release()
        self.title(f"Sakura Wars V (PC port){' ' + release if release else ''}: install")
        self.geometry("860x600")
        self.minsize(780, 540)
        self.protocol("WM_DELETE_WINDOW", self.cancel)
        self.messages = queue.Queue()
        self.busy = False
        self.proc = None
        self.cancel_file = None
        self.page = 0
        self.installed = False
        # what the pages find out
        self.mode = tk.StringVar(value="new")
        self.existing = tk.StringVar()
        self.status = None                       # the engine's "status" of self.existing
        self.disc = tk.StringVar()
        self.disc_header = None                  # the engine's "disc" (stage header) of self.disc
        self.undub_src = tk.StringVar(value="none")
        self.undub_image = tk.StringVar()
        self.ps2 = tk.StringVar()
        self.jpn = tk.StringVar()
        self.undub_ok = None                     # what the undub check said (text), None: not checked
        self.key_mode = tk.StringVar(value="paste")
        self.key_text = tk.StringVar()           # the key: in memory only, never written anywhere
        self.key_file = tk.StringVar()
        self.key_ok = None                       # the identification text once key and images are checked
        self.identified = {}                     # role -> full "disc" event
        self.dest = tk.StringVar(value=default_dest())
        self.shortcut = tk.BooleanVar(value=True)
        self.start_version = tk.StringVar(value="us")
        self.tools = None                        # (ok, text) of --check-tools
        self.result = None
        for var in (self.disc,):
            var.trace_add("write", lambda *_: self.forget("disc"))
        for var in (self.undub_src, self.undub_image, self.ps2, self.jpn):
            var.trace_add("write", lambda *_: self.forget("undub"))
        for var in (self.key_mode, self.key_text, self.key_file):
            var.trace_add("write", lambda *_: self.forget("key"))
        self.existing.trace_add("write", lambda *_: self.forget("existing"))
        self.mode.trace_add("write", lambda *_: self.forget("mode"))

        style = ttk.Style(self)
        if eng.WINDOWS and "vista" in style.theme_names():
            style.theme_use("vista")
        elif "clam" in style.theme_names() and not eng.WINDOWS:
            style.theme_use("clam")
        if eng.WINDOWS:
            base = ("Segoe UI", 10)
        else:
            import tkinter.font as tkfont
            base = (tkfont.nametofont("TkDefaultFont").actual("family"), 10)
        style.configure(".", font=base)
        style.configure("TButton", padding=(10, 3))
        style.configure("Title.TLabel", font=(base[0], 15))
        style.configure("Step.TLabel", foreground="#555555", padding=(14, 5))
        style.configure("Skipped.TLabel", foreground="#b0b0b0", padding=(14, 5))
        style.configure("Now.TLabel", font=(base[0], 10, "bold"), padding=(14, 5))
        style.configure("Good.TLabel", foreground="#18794e")
        style.configure("Bad.TLabel", foreground="#b42318")
        style.configure("Grey.TLabel", foreground="#666666")
        self.mono = ("Consolas", 9) if eng.WINDOWS else ("TkFixedFont", 9)

        side = ttk.Frame(self, padding=(0, 16))
        side.pack(side="left", fill="y")
        self.step_labels = [ttk.Label(side, text=f"{n + 1}. {name}", style="Step.TLabel") for n, name in enumerate(STEPS)]
        for label in self.step_labels:
            label.pack(anchor="w")
        ttk.Separator(self, orient="vertical").pack(side="left", fill="y")
        bar = ttk.Frame(self, padding=12)
        bar.pack(side="bottom", fill="x")
        self.cancel_button = ttk.Button(bar, text="Cancel", command=self.cancel)
        self.cancel_button.pack(side="right")
        self.next_button = ttk.Button(bar, text="Next", command=self.next)
        self.next_button.pack(side="right", padx=8)
        self.back_button = ttk.Button(bar, text="Back", command=self.back)
        self.back_button.pack(side="right")
        ttk.Button(bar, text="Licences", command=self.licences).pack(side="left")
        self.licences_window = None
        ttk.Separator(self, orient="horizontal").pack(side="bottom", fill="x")
        self.body = ttk.Frame(self, padding=(22, 16))
        self.body.pack(side="left", fill="both", expand=True)
        self.show(0)
        self.after(50, self.poll)

    # ---------------------------------------------------------------- the frame around the pages
    def show(self, page):
        self.page = page
        for child in self.body.winfo_children():
            child.destroy()
        for n, label in enumerate(self.step_labels):
            label.configure(style="Now.TLabel" if n == page else "Skipped.TLabel" if self.skipped(n) else "Step.TLabel")
        self.next_button.configure(text=self.next_label(page), state="normal")
        self.back_button.configure(state="normal" if 0 < page < INSTALL else "disabled", command=self.back)
        self.cancel_button.configure(state="disabled" if page == DONE else "normal")
        getattr(self, "page_" + STEPS[page].lower().replace(" ", "_").replace("wii_common_", ""))()
        self.fit()

    def next_label(self, page):
        if page == SUMMARY:
            return {"uninstall": "Uninstall", "remove": "Remove"}.get(self.mode.get(), "Install")
        return "Close" if page == DONE else "Next"

    def skipped(self, page):
        m = self.mode.get()
        base = (self.status or {}).get("data_version", "us")
        if page == DISC:
            return m in ("remove", "uninstall") or (m == "add" and base == "us")
        if page == UNDUB:
            return m not in ("new",) and not (m == "add" and base == "us")
        if page == KEY:
            return m in ("remove", "uninstall") or (m == "add" and base == "us" and self.undub_src.get() != "image")
        if page == DEST:
            return m in ("remove", "uninstall", "repair")
        return False

    def fit(self):
        self.update_idletasks()
        need = min(self.winfo_reqheight(), self.winfo_screenheight() - 80)
        if need > self.winfo_height():
            self.geometry(f"{self.winfo_width()}x{need}")

    def heading(self, title, text=""):
        ttk.Label(self.body, text=title, style="Title.TLabel").pack(anchor="w", pady=(0, 10))
        if text:
            self.text(text)

    def text(self, text, style="TLabel", pady=(0, 8), parent=None, padx=0):
        label = ttk.Label(parent or self.body, text=text, wraplength=WRAP - padx, justify="left", style=style)
        label.pack(anchor="w", pady=pady, padx=(padx, 0))
        return label

    def copyable(self, text, height, parent=None):
        box = tk.Text(parent or self.body, height=height, width=80, font=self.mono, relief="solid", borderwidth=1,
                      wrap="word", padx=6, pady=4)
        box.insert("1.0", text)
        box.configure(state="disabled")
        box.pack(anchor="w", fill="x", pady=(0, 8))
        return box

    def file_row(self, var, title, types=IMAGES, folder=False, on_pick=None, parent=None):
        row = ttk.Frame(parent or self.body)
        row.pack(fill="x", pady=(0, 6))
        entry = ttk.Entry(row, textvariable=var)
        entry.pack(side="left", fill="x", expand=True)

        def browse():
            start = var.get().strip()
            initial = str(Path(start).parent if start and not folder else start) if start else None
            if folder:
                chosen = filedialog.askdirectory(parent=self, title=title, initialdir=initial or str(Path.home()))
            else:
                chosen = filedialog.askopenfilename(parent=self, title=title, filetypes=types, initialdir=initial or str(Path.home()))
            if chosen:
                var.set(str(Path(chosen)))
                if on_pick:
                    on_pick()
        button = ttk.Button(row, text="Browse...", command=browse)
        button.pack(side="left", padx=(8, 0))
        entry.bind("<Return>", lambda _: on_pick and on_pick())
        return entry, button

    def result_label(self):
        return self.text("", pady=(4, 6))

    def set_result(self, label, text, good):
        if label is not None and label.winfo_exists():
            label.configure(text=text, style="Good.TLabel" if good is True else "Bad.TLabel" if good is False else "TLabel")
            self.fit()

    def next(self):
        if self.busy:
            return
        if self.page == DONE:
            self.destroy()
            return
        check = getattr(self, "leave_" + STEPS[self.page].lower().replace(" ", "_").replace("wii_common_", ""), None)
        if check is not None:
            check(lambda: self.show(self.following(self.page)))
        else:
            self.show(self.following(self.page))

    def following(self, page):
        page += 1
        while page < DONE and self.skipped(page):
            page += 1
        return page

    def back(self):
        if not self.busy and self.page > 0:
            page = self.page - 1
            while page > 0 and self.skipped(page):
                page -= 1
            self.show(page)

    def cancel(self):
        if self.busy and self.proc is not None:
            if messagebox.askyesno("Install", "Stop the installation?\n\nWhat has been written stays, and installing again "
                                   "continues from there.", parent=self):
                if self.cancel_file:
                    self.cancel_file.set()
                self.install_status_set("Stopping (at the next safe point)...", None)
        elif self.busy:
            return
        elif self.installed or self.page in (0, DONE) or messagebox.askyesno("Install", "Leave the installer?", parent=self):
            self.destroy()

    def forget(self, what):
        """A choice has changed: what was checked on its basis is checked again."""
        if what in ("disc", "mode", "existing"):
            self.disc_header = None
            self.key_ok = None
        if what in ("undub", "mode", "existing"):
            self.undub_ok = None
            if what == "undub":
                self.key_ok = None
        if what == "key":
            self.key_ok = None
        if what in ("mode", "existing"):
            self.status = None
        if self.page == TASK and what == "mode" and getattr(self, "folder_frame", None) is not None:
            self.task_shown()
        if self.page == UNDUB and what == "undub" and getattr(self, "undub_widgets", None):
            self.undub_shown()

    def licences(self):
        """The Licences button: what this installer carries of others, and every licence's text."""
        if self.licences_window is not None and self.licences_window.winfo_exists():
            self.licences_window.lift()
            return
        folder = eng.ROOT / "licences"
        files = sorted(p for p in folder.glob("*") if p.is_file()) if folder.is_dir() else []
        window = self.licences_window = tk.Toplevel(self)
        window.title("Licences")
        window.geometry("900x560")
        bar = ttk.Frame(window, padding=8)
        bar.pack(side="bottom", fill="x")
        ttk.Button(bar, text="Close", command=window.destroy).pack(side="right")
        left = ttk.Frame(window, padding=(8, 8, 0, 0))
        left.pack(side="left", fill="y")
        names = tk.Listbox(left, width=34, exportselection=False, activestyle="none", relief="solid", borderwidth=1)
        names.pack(side="left", fill="y")
        right = ttk.Frame(window, padding=(8, 8, 8, 0))
        right.pack(side="left", fill="both", expand=True)
        scroll = ttk.Scrollbar(right, orient="vertical")
        scroll.pack(side="right", fill="y")
        box = tk.Text(right, font=self.mono, relief="solid", borderwidth=1, wrap="word", padx=8, pady=6, yscrollcommand=scroll.set)
        box.pack(side="left", fill="both", expand=True)
        scroll.configure(command=box.yview)
        if not files:
            box.insert("1.0", f"No licence files found ({folder}): this is a development run, not an unpacked installer.")
        for p in files:
            names.insert("end", p.name)

        def choose(n):
            names.selection_clear(0, "end")
            names.selection_set(n)
            box.configure(state="normal")
            box.delete("1.0", "end")
            box.insert("1.0", files[n].read_text(encoding="utf-8", errors="replace"))
            box.configure(state="disabled")
        names.bind("<<ListboxSelect>>", lambda _: names.curselection() and choose(names.curselection()[0]))
        window.choose = choose
        if files:
            first = next((i for i, p in enumerate(files) if p.name.upper().startswith("README")), 0)
            choose(first)

    # ---------------------------------------------------------------- work off the window's thread
    def work(self, job, on_done):
        """Runs job() on a thread; on_done(result, error) on the window's thread."""
        self.busy = True
        self.next_button.configure(state="disabled")
        self.back_button.configure(state="disabled")

        def run():
            try:
                self.messages.put(("done", on_done, job(), None))
            except Exception as e:   # (shown, not lost with the thread)
                self.messages.put(("done", on_done, None, f"{type(e).__name__}: {e}"))
        threading.Thread(target=run, daemon=True).start()

    def poll(self):
        try:
            while True:
                m = self.messages.get_nowait()
                if m[0] == "done":
                    self.busy = False
                    if self.page < INSTALL:
                        self.next_button.configure(state="normal")
                        self.back_button.configure(state="normal" if self.page > 0 else "disabled")
                    m[1](m[2], m[3])
                elif m[0] == "event":
                    self.on_event(m[1])
                elif m[0] == "exit":
                    self.on_exit(m[1])
        except queue.Empty:
            pass
        self.after(50, self.poll)

    # ---------------------------------------------------------------- 1. Checks
    def page_checks(self):
        self.heading("Before installing", "This builds the PC port of \"Sakura Wars: So Long, My Love\" on this "
                     "computer from your own Wii disc image. Nothing of the game is part of this installer and nothing "
                     "is downloaded. This page checks what the computer needs.")
        rows = ttk.Frame(self.body)
        rows.pack(fill="x")
        self.check_rows = rows
        self.checks_shown()
        if self.tools is None and self.engine.available():
            def job():
                return self.engine.run(["--check-tools"])

            def done(result, error):
                if error:
                    self.tools = (False, error)
                else:
                    code, events = result
                    t = eng.first(events, "tools")
                    self.tools = (True, t.get("cc", "")) if code == 0 and t else (False, eng.error_text(events))
                if self.page == CHECKS:
                    self.checks_shown()
            self.work(job, done)

    def checks_shown(self):
        for child in self.check_rows.winfo_children():
            child.destroy()
        rows = []
        v = sys.version_info
        own = Path(sys.executable).resolve().is_relative_to((eng.ROOT / "python").resolve())
        rows.append((True, f"Python {v.major}.{v.minor}.{v.micro} with Tk {tk.TkVersion}",
                     "the one that comes with the installer" if own else f"this computer's ({sys.executable})"))
        if not self.engine.available():
            rows.append((False, "The installer program is missing", f"{self.engine.exe} was not found: unpack the whole archive."))
        if eng.WINDOWS:
            arch = platform.machine().upper()
            rows.append((arch in ("AMD64", "ARM64", "X86_64"), f"Windows, {platform.machine() or 'unknown'}",
                         "64-bit Windows 10 or 11 is needed: the bundled compiler is a 64-bit program (the game is 32-bit)."))
        if self.tools is None:
            rows.append((None, "Build tools: checking...", ""))
        elif self.tools[0]:
            bundled = eng.WINDOWS
            rows.append((True, "Build tools: " + ("bundled with the installer (clang, lld-link)" if bundled else
                                                  "clang and the 32-bit libraries the game needs are installed"),
                         self.tools[1]))
        else:
            rows.append((False, "Build tools: something is missing", "The game is compiled on this computer, so it "
                         "needs the C compiler clang and the 32-bit libraries below. Install them with your distribution's "
                         "package manager, then run the installer again. (You can go on now to look at the next pages.)"))
        if not eng.WINDOWS:
            display = bool(os.environ.get("DISPLAY") or os.environ.get("WAYLAND_DISPLAY"))
            rows.append((True if display else None, "A display for the game's test run" if display else "No display",
                         "" if display else "the installed game is not test-started"))
        free = free_space(default_dest())
        rows.append((True if free >= NEED_BASE + NEED_UNDUB else None if free >= NEED_BASE else False,
                     f"Free space where the default folder would be ({default_dest()}): {gb(free)}",
                     f"The game needs about {gb(NEED_BASE)}, {gb(NEED_BASE + NEED_UNDUB)} with the undub. "
                     "Another drive can be chosen later."))
        for good, title, detail in rows:
            row = ttk.Frame(self.check_rows)
            row.pack(anchor="w", fill="x", pady=3)
            ttk.Label(row, text=OK if good else NOTE if good is None else BAD, width=4,
                      style="Good.TLabel" if good else "TLabel" if good is None else "Bad.TLabel").pack(side="left", anchor="n")
            col = ttk.Frame(row)
            col.pack(side="left", fill="x")
            ttk.Label(col, text=title, wraplength=WRAP - 40, justify="left").pack(anchor="w")
            if detail:
                ttk.Label(col, text=detail, wraplength=WRAP - 40, style="Grey.TLabel", justify="left").pack(anchor="w")
        if self.tools is not None and not self.tools[0]:
            self.copyable(self.tools[1], min(14, 2 + self.tools[1].count("\n")), parent=self.check_rows)
        self.text("This installer carries programs of others (Python, Tcl/Tk, the undub patcher's code, LLVM on Windows), "
                  "each under its own licence: the Licences button shows them.", "Grey.TLabel", pady=(12, 0), parent=self.check_rows)
        self.fit()

    # ---------------------------------------------------------------- 2. Task
    def page_task(self):
        self.heading("What do you want to do?")
        for value, title, detail in TASKS:
            ttk.Radiobutton(self.body, text=title, variable=self.mode, value=value).pack(anchor="w", pady=(6, 0))
            ttk.Label(self.body, text=detail, wraplength=WRAP - 30, style="Grey.TLabel", justify="left").pack(anchor="w", padx=(22, 0))
        self.folder_frame = ttk.Frame(self.body)
        self.folder_frame.pack(fill="x", pady=(12, 0))
        self.task_shown()

    def task_shown(self):
        for child in self.folder_frame.winfo_children():
            child.destroy()
        if self.mode.get() == "new":
            return
        self.text("The installation's folder (the one with sakurawars5.ini):", pady=(0, 2), parent=self.folder_frame)
        self.file_row(self.existing, "The installation's folder", folder=True, on_pick=self.check_existing, parent=self.folder_frame)
        self.existing_result = self.text("", parent=self.folder_frame)
        if self.status is not None:
            self.show_status()
        elif self.existing.get().strip():
            self.check_existing()

    def check_existing(self, then=None):
        folder = self.existing.get().strip()
        if not folder:
            self.set_result(self.existing_result, "Choose the folder first.", False)
            return

        def job():
            return self.engine.run(["--status", "--dest", folder])

        def done(result, error):
            if error:
                self.set_result(self.existing_result, error, False)
                return
            code, events = result
            self.status = eng.first(events, "status")
            if code != 0 or not self.status:
                self.status = None
                self.set_result(self.existing_result, eng.error_text(events), False)
                return
            if self.page == TASK:
                self.show_status()
            if then and self.status_fits() is None:
                then()
        self.set_result(self.existing_result, "Reading the folder...", None)
        self.work(job, done)

    def describe_status(self):
        s = self.status
        if not s or not s.get("installation"):
            return "This folder is not an installation of the port."
        name = {"us": "the US Wii release", "undub": "the undub", "custom": "modified data"}
        lines = [f"An installation with {name.get(s['data_version'], s['data_version'])}."]
        if s.get("overlay"):
            other = name.get(s.get("overlay_version", ""), "a second version")
            lines.append(f"Second version: {other}, " + (f"complete ({s.get('overlay_files', 0)} files, {gb(s.get('overlay_bytes', 0))})."
                                                         if s.get("overlay_complete") else
                                                         f"INCOMPLETE ({s.get('overlay_missing', 0)} files missing): adding it again repairs it."))
        else:
            lines.append("No second version.")
        if not s.get("program"):
            lines.append("The game's program is missing: Repair builds it.")
        elif not s.get("built_by_this"):
            lines.append("The program was built by another installer version: Repair builds it again with this one.")
        return "\n".join(lines)

    def status_fits(self):
        """None when the chosen task can be done with this installation, else why not."""
        s, m = self.status, self.mode.get()
        if not s or not s.get("installation"):
            return "This folder is not an installation of the port (no sakurawars5.ini with its data). Choose another folder, or a new installation."
        if m == "add":
            if s["data_version"] == "custom":
                return "This installation has modified data; a second version cannot be added to it."
            if s.get("overlay") and s.get("overlay_complete"):
                return None   # (made again: re-running is safe; the Undub page says so)
        if m == "remove" and not s.get("overlay"):
            return "This installation has no second version to remove."
        return None

    def show_status(self):
        why = self.status_fits()
        self.set_result(self.existing_result, self.describe_status() + ("" if why is None else "\n" + why), why is None)

    def leave_task(self, go):
        if self.mode.get() == "new":
            go()
            return
        if self.status is None:
            self.check_existing(then=go)
            return
        if self.status_fits() is None:
            go()
        else:
            self.show_status()

    # ---------------------------------------------------------------- 3. Game disc
    def disc_role(self):
        m = self.mode.get()
        base = (self.status or {}).get("data_version", "us")
        if m == "add":
            return "us", "The US Wii disc image to add to the undub installation"
        if m == "repair":
            return base, ("The disc image of this installation's version (the " + ("undub image" if base == "undub" else "US Wii disc") + ")")
        return "us", "Your image of the US Wii disc \"Sakura Wars: So Long, My Love\" (SAKENS)"

    def page_game_disc(self):
        self.heading("The game disc")
        role, title = self.disc_role()
        self.text(title + ", as .iso, .wbfs or .ciso (a dump of your own disc, for example made with CleanRip or "
                  "a USB loader):", pady=(0, 2))
        self.file_row(self.disc, "The Wii disc image", on_pick=self.check_disc)
        self.disc_result = self.result_label()
        self.text("The image is identified from its header now; reading its contents needs the Wii common key, which "
                  "is asked for further on. .rvz, .wia and .gcz images: convert them to ISO with Dolphin first "
                  "(right-click the game > Convert File... > Format: ISO).", "Grey.TLabel")
        if self.disc_header:
            self.set_result(self.disc_result, self.header_text(self.disc_header), True)

    @staticmethod
    def header_text(h):
        return (f"{h.get('format')} image of \"{h.get('title')}\", game ID {h.get('id')}, disc {h.get('disc')}, revision "
                f"{h.get('revision')}: the right game. " + ("Its contents are read with the Wii common key." if h.get("needs_key")
                                                            else "It is not encrypted."))

    def probe(self, path, label, on_ok):
        """--check-disc --header-only of one image"""
        path = path.strip().strip('"')
        if not path:
            self.set_result(label, "Choose the image first.", False)
            return
        if Path(path).suffix.lower() in CONVERT:
            self.set_result(label, f"{Path(path).suffix} images cannot be read by the installer. Convert it to ISO with "
                            "Dolphin: right-click the game > Convert File... > Format: ISO, then choose the .iso here.", False)
            return

        def job():
            return self.engine.run(["--check-disc", "--header-only", "--disc", path])

        def done(result, error):
            if error:
                self.set_result(label, error, False)
                return
            code, events = result
            h = eng.first(events, "disc")
            if code == 0 and h:
                on_ok(h)
            else:
                errs = eng.errors(events)
                hint = HINTS.get(errs[0].get("code"), "") if errs else ""
                if errs and errs[0].get("code") == "not-image" and is_iso9660(path):
                    hint = ("This is a CD/DVD image (ISO 9660), not a Wii disc: a PS2 disc, for example. The PS2 disc 2 "
                            "for the undub is chosen on the Undub page; here the Wii disc image is needed.")
                self.set_result(label, eng.error_text(events) + ("\n" + hint if hint else ""), False)
        self.set_result(label, "Reading the image's header...", None)
        self.work(job, done)

    def check_disc(self, then=None):
        def ok(h):
            self.disc_header = h
            self.set_result(self.disc_result, self.header_text(h), True)
            if then:
                then()
        self.probe(self.disc.get(), self.disc_result, ok)

    def leave_game_disc(self, go):
        if self.disc_header:
            go()
        else:
            self.check_disc(then=go)

    # ---------------------------------------------------------------- 4. Undub
    def page_undub(self):
        add = self.mode.get() == "add"
        self.heading("The undub" + (" (added to this installation)" if add else ""))
        self.text("The fan undub (sakura-wars-v-wii-undub) gives the game the Japanese voices of the PS2 release, the "
                  "characters' original names and English subtitles in the movies. It is installed next to the US "
                  "release (about 4 GB more); the game's PC settings (F1) then switch between the two at the next start. "
                  "Save games work with both. It can also be added later: run this installer again and choose "
                  "\"Add the other version\".")
        choices = [("image", "I have an undub image",
                    "An .iso or .wbfs made with the undub patcher (any of its versions; the first one's misaligned text "
                    "tables, which crash the Wii game in battle, are repaired by the PC game when it reads them)."),
                   ("discs", "Make it from my discs",
                    "Made here from your PS2 disc 2 \"Japanese Voice Over\" (SLUS-21930) and the US Wii files, "
                    "with the undub patcher's own recipe: every file is checked against the undub's reference. "
                    "No other tool and no ISO is needed; it takes a few minutes.")]
        if not add:
            choices.insert(0, ("none", "No undub", "Only the US release is installed."))
        if add and self.undub_src.get() == "none":
            self.undub_src.set("image")
        if add and (self.status or {}).get("overlay"):
            self.text("This installation has the undub already: it is checked and made again where needed "
                      "(files that are complete are kept).", "Grey.TLabel")
        self.undub_widgets = {}
        for value, title, detail in choices:
            ttk.Radiobutton(self.body, text=title, variable=self.undub_src, value=value,
                            command=self.undub_shown).pack(anchor="w", pady=(6, 0))
            ttk.Label(self.body, text=detail, wraplength=WRAP - 30, style="Grey.TLabel", justify="left").pack(anchor="w", padx=(22, 0))
            frame = ttk.Frame(self.body)
            frame.pack(fill="x", padx=(22, 0))
            self.undub_widgets[value] = frame
            if value == "image":
                self.file_row(self.undub_image, "The undub image", parent=frame)
            elif value == "discs":
                ttk.Label(frame, text="PS2 disc 2, \"Japanese Voice Over\" (SLUS-21930), as an ISO (required):").pack(anchor="w")
                self.file_row(self.ps2, "PS2 disc 2 (Japanese Voice Over)", types=PS2_IMAGES, parent=frame)
                ttk.Label(frame, text="The Japanese PS2 release (SLPM-67009), as an ISO (optional: only for the Japanese "
                                      "sound track of one late movie, mv3320; without it that movie keeps the Wii's "
                                      "sound):", wraplength=WRAP - 40, justify="left").pack(anchor="w")
                self.file_row(self.jpn, "The Japanese release (optional)", types=PS2_IMAGES, parent=frame)
        self.undub_result = self.result_label()
        self.undub_shown()
        if self.undub_ok:
            self.set_result(self.undub_result, self.undub_ok, True)

    def undub_shown(self):
        src = self.undub_src.get()
        for value, frame in self.undub_widgets.items():
            for w in frame.winfo_children():
                for x in [w] + list(w.winfo_children()):
                    try:
                        x.configure(state="normal" if value == src else "disabled")
                    except tk.TclError:
                        pass
        for n, label in enumerate(self.step_labels):
            label.configure(style="Now.TLabel" if n == self.page else "Skipped.TLabel" if self.skipped(n) else "Step.TLabel")

    def leave_undub(self, go):
        src = self.undub_src.get()
        if src == "none" or self.undub_ok:
            go()
            return

        def ok(text):
            self.undub_ok = text
            self.set_result(self.undub_result, text, True)
            go()
        if src == "image":
            def header(h):
                ok("Undub image: " + self.header_text(h) + " Whether it is the undub is seen when it is read (next page).")
            self.probe(self.undub_image.get(), self.undub_result, header)
            return
        ps2, jpn = self.ps2.get().strip().strip('"'), self.jpn.get().strip().strip('"')
        if not ps2:
            self.set_result(self.undub_result, "Choose the PS2 disc 2 image first.", False)
            return
        args = ["--check-disc", "--ps2-disc", ps2] + (["--jpn-disc", jpn] if jpn else [])
        if self.mode.get() == "add":   # the installed files are checked too (they are the Wii-side inputs)
            args = ["--check-disc", "--dest", self.existing.get().strip(), "--ps2-disc", ps2] + (["--jpn-disc", jpn] if jpn else [])
        # (--check-disc without --disc checks only the PS2 discs; see swv-install's main)

        def job():
            return self.engine.run(args)

        def done(result, error):
            if error:
                self.set_result(self.undub_result, error, False)
                return
            code, events = result
            if code == 0:
                says = [e["text"].strip() for e in events if e.get("t") == "say" and ("PS2" in e["text"] or "Japanese" in e["text"] or "mv3320" in e["text"])]
                ok("\n".join(says) or "The discs can be used.")
            else:
                self.set_result(self.undub_result, eng.error_text(events), False)
        self.set_result(self.undub_result, "Checking the PS2 disc" + ("s" if jpn else "") + "...", None)
        self.work(job, done)

    # ---------------------------------------------------------------- 5. The Wii common key
    def images(self):
        """[(role, path)] of the Wii images this run reads"""
        m, out = self.mode.get(), []
        if not self.skipped(DISC):
            out.append(("disc", self.disc.get().strip().strip('"')))
        if not self.skipped(UNDUB) and self.undub_src.get() == "image":
            out.append(("second", self.undub_image.get().strip().strip('"')))
        return out if m not in ("remove", "uninstall") else []

    def beside_key(self):
        """a key file next to the installer (the folder of the AppImage, when it is one: SWV_KEY_DIR)"""
        dirs = [eng.ROOT] + ([Path(os.environ["SWV_KEY_DIR"])] if os.environ.get("SWV_KEY_DIR") else [])
        for d in dirs:
            for name in ("common-key.bin", "common-key.txt"):
                p = d / name
                if p.is_file():
                    return p
        return None

    def page_key(self):
        self.heading("The Wii common key")
        self.text("A Wii disc image is encrypted. Reading it needs the Wii \"common key\": 16 bytes (32 hex digits) that "
                  "every Wii console has and every Wii disc tool uses. It is not part of this installer, and the installer "
                  "cannot supply or download it: you provide it yourself, for example from a key dump of your own console.")
        self.text("It is only used to read the image(s). It is not saved, shown or written to any log; the next run "
                  "asks again.", "Grey.TLabel")
        beside = self.beside_key()
        if beside:
            ttk.Radiobutton(self.body, text=f"Use {beside} (next to the installer)", variable=self.key_mode,
                            value="beside").pack(anchor="w")
        ttk.Radiobutton(self.body, text="Paste or type the key (32 hex digits; what you type is hidden):",
                        variable=self.key_mode, value="paste").pack(anchor="w", pady=(4, 0))
        row = ttk.Frame(self.body)
        row.pack(fill="x", padx=(22, 0), pady=(2, 6))
        self.key_entry = ttk.Entry(row, textvariable=self.key_text, show="*", width=44)
        self.key_entry.pack(side="left")
        ttk.Radiobutton(self.body, text="Use a key file (16 bytes, or a text file with the 32 hex digits):",
                        variable=self.key_mode, value="file").pack(anchor="w")
        frame = ttk.Frame(self.body)
        frame.pack(fill="x", padx=(22, 0))
        self.file_row(self.key_file, "The key file", types=(("Key files", "*.bin *.txt *.key"), ("All files", "*.*")), parent=frame)
        imgs = self.images()
        self.text("Next checks the key, then reads " + ("the image" if len(imgs) == 1 else f"the {len(imgs)} images")
                  + " in full (the program on the disc and its file list).", "Grey.TLabel", pady=(6, 2))
        self.key_result = self.result_label()
        if self.key_ok:
            self.set_result(self.key_result, self.key_ok, True)

    def key_args(self):
        """(arguments, stdin text) that give the engine the key as this page has it"""
        m = self.key_mode.get()
        if m == "paste":
            return ["--common-key-stdin"], self.key_text.get()
        if m == "file":
            return ["--common-key-file", self.key_file.get().strip().strip('"')], None
        return [], None

    def leave_key(self, go):
        if self.key_ok:
            go()
            return
        if self.key_mode.get() == "paste" and not self.key_text.get().strip():
            self.set_result(self.key_result, "Paste the key first.", False)
            return
        if self.key_mode.get() == "file" and not self.key_file.get().strip():
            self.set_result(self.key_result, "Choose the key file first.", False)
            return
        kargs, key = self.key_args()
        imgs = self.images()

        def job():
            code, events = self.engine.run(["--check-key"] + kargs, key)
            if code != 0:
                return code, events, None
            args = ["--check-disc"] + kargs
            for role, path in imgs:
                args += ["--disc" if role == "disc" else "--undub-disc", path]
            code2, events2 = self.engine.run(args, key)
            return code2, events2, events

        def done(result, error):
            if error:
                self.set_result(self.key_result, error, False)
                return
            code, events, key_events = result
            if key_events is None:
                self.set_result(self.key_result, eng.error_text(events), False)
                return
            if code != 0:
                errs = eng.errors(events)
                hint = HINTS.get(errs[0].get("code"), "") if errs else ""
                self.set_result(self.key_result, "The key is right, but: " + eng.error_text(events) + ("\n" + hint if hint else ""), False)
                return
            discs = [e for e in events if e.get("t") == "disc"]
            self.identified = {e["role"]: e for e in discs}
            problem = self.versions_problem()
            lines = ["The key is the Wii common key (its fingerprint matches)."]
            name = {"us": "the US Wii release", "undub": "the undub", "custom": "an image with modified data"}
            for e in discs:
                lines.append(f"{Path(e['path']).name}: {name.get(e.get('version'), e.get('version'))} "
                             f"({e.get('files')} files, {gb(e.get('bytes', 0))}; main.dol SHA-1 {e.get('dol_sha1', '')[:12]}...)")
            if problem:
                self.set_result(self.key_result, "\n".join(lines) + "\n" + problem, False)
                return
            self.key_ok = "\n".join(lines)
            self.set_result(self.key_result, self.key_ok, True)
            go()
        self.set_result(self.key_result, "Checking the key and reading the image" + ("s" if len(imgs) > 1 else "") + "...", None)
        self.work(job, done)

    def versions_problem(self):
        """the images are of the versions this task needs"""
        m = self.mode.get()
        disc = self.identified.get("disc", {}).get("version")
        second = self.identified.get("second", {}).get("version")
        base = (self.status or {}).get("data_version", "us")
        if m == "new" and self.undub_src.get() != "none" and disc != "us":
            return ("The game disc image is not the US release (it is " + str(disc) + "): give the US image as the game disc "
                    "and the undub on the Undub page, or choose \"No undub\" there to install this image alone.")
        if second is not None and second != "undub":
            return "The undub image is not the undub (it is " + str(second) + ")."
        if m == "add" and base == "undub" and disc != "us":
            return "This installation has the undub; the image to add must be the US release."
        if m == "repair" and disc not in (base,):
            return f"This installation's data is the {base} version; give that version's image to repair it."
        return None

    # ---------------------------------------------------------------- 6. Destination and options
    def will_have_both(self):
        m = self.mode.get()
        if m == "new":
            return self.undub_src.get() != "none"
        return m == "add" or bool((self.status or {}).get("overlay"))

    def page_destination(self):
        new = self.mode.get() == "new"
        self.heading("Where, and options" if new else "Options")
        if new:
            self.text("The folder to install into (it is created; everything the game needs goes into it):", pady=(0, 2))
            self.file_row(self.dest, "Install into", folder=True, on_pick=self.space_shown)
            self.space_label = self.text("", pady=(0, 8))
            self.dest.trace_add("write", lambda *_: self.space_shown())
            self.space_shown()
        else:
            self.text(f"Installation: {self.existing.get().strip()}")
        if new:
            ttk.Checkbutton(self.body, text=("Add the game to the start menu" if eng.WINDOWS else
                                             "Add the game to the applications menu (a .desktop file)"),
                            variable=self.shortcut).pack(anchor="w", pady=(4, 2))
        if self.will_have_both():
            self.text("With both versions installed, the game starts with:", pady=(8, 2))
            ttk.Radiobutton(self.body, text="The US Wii release (English voices)", variable=self.start_version, value="us").pack(anchor="w", padx=(22, 0))
            ttk.Radiobutton(self.body, text="The undub (Japanese voices, original names, subtitled movies)",
                            variable=self.start_version, value="undub").pack(anchor="w", padx=(22, 0))
            self.text("This is the \"Game version\" row of the game's PC settings (F1), which can change it later.", "Grey.TLabel")

    def needed(self):
        m = self.mode.get()
        n = 0.0
        if m == "new":
            n = NEED_BASE + (NEED_UNDUB if self.undub_src.get() != "none" else 0)
        elif m == "add":
            n = NEED_UNDUB
        return n

    def space_shown(self):
        if getattr(self, "space_label", None) is None or not self.space_label.winfo_exists():
            return
        d = self.dest.get().strip()
        free = free_space(d) if d else -1
        need = self.needed()
        good = free < 0 or free >= need
        self.set_result(self.space_label, f"Needs about {gb(need)}; free there: {gb(free) if free >= 0 else 'unknown'}."
                        + ("" if good else " Not enough: choose a folder on another drive, or free some space."), good)

    def leave_destination(self, go):
        if self.mode.get() != "new":
            go()
            return
        d = self.dest.get().strip()
        if not d:
            self.set_result(self.space_label, "Choose the folder first.", False)
            return
        p = Path(d).expanduser()
        if p.exists() and not p.is_dir():
            self.set_result(self.space_label, f"{p} is a file, not a folder.", False)
            return
        if free_space(p) >= 0 and free_space(p) < self.needed() and not (p / "data" / "files").is_dir():
            self.space_shown()
            return
        self.dest.set(str(p.resolve()))
        go()

    # ---------------------------------------------------------------- 7. Summary
    def target(self):
        return self.dest.get().strip() if self.mode.get() == "new" else self.existing.get().strip()

    def engine_args(self):
        """(arguments, stdin) of the install run (and the command line shown, without the key)"""
        m = self.mode.get()
        args = []
        if m == "remove":
            return ["--remove-version", "--dest", self.target()], None
        if not self.skipped(DISC):
            args += ["--disc", self.disc.get().strip().strip('"')]
        if not self.skipped(UNDUB):
            src = self.undub_src.get()
            if src == "image":
                args += ["--undub-disc", self.undub_image.get().strip().strip('"')]
            elif src == "discs":
                args += ["--ps2-disc", self.ps2.get().strip().strip('"')]
                if self.jpn.get().strip():
                    args += ["--jpn-disc", self.jpn.get().strip().strip('"')]
        args += ["--dest", self.target()]
        if self.will_have_both() and not self.skipped(DEST):
            args += ["--start-version", self.start_version.get()]
        key = None
        if not self.skipped(KEY):
            kargs, key = self.key_args()
            args += kargs
        return args, key

    def command_line(self):
        args, _key = self.engine_args()

        def q(a):
            return f'"{a}"' if (" " in a or not a) else a
        # the program the player started: the Windows setup program or the AppImage (both say so), else this folder's
        prog = os.environ.get("SWV_INSTALLER_PROG") or ("swv-install.exe" if eng.WINDOWS else "./swv-install")
        if not eng.WINDOWS and "/" not in prog:
            prog = "./" + prog
        line = q(prog) + " " + " ".join(q(a) for a in args)
        return line.replace("--common-key-stdin", "--common-key-file KEYFILE")

    def page_summary(self):
        m = self.mode.get()
        if m == "uninstall":
            self.page_uninstall()
            return
        self.heading({"new": "Ready to install", "add": "Ready to add the other version", "remove": "Ready to remove the second version",
                      "repair": "Ready to repair"}[m])
        does = []
        base = (self.status or {}).get("data_version", "us")
        if m == "new":
            does += [f"Into {self.target()}:",
                     "the game data is extracted from the disc image (6.2 GB)",
                     "the game's program is compiled on this computer from the port's source and linked (635 parts; "
                     "about a minute on a fast machine, several on a slow one), then test-started for a few seconds"]
        if m in ("new", "add"):
            src = self.undub_src.get()
            if m == "add" and base == "undub":
                does.append("the files of the US release that differ from the undub are installed next to it (about 4 GB)")
            elif src == "image":
                does.append("the undub image's files that differ from the US release are installed next to it (about 4 GB)")
            elif src == "discs":
                does.append("the undub is made from your PS2 disc" + (" and the Japanese release" if self.jpn.get().strip() else "")
                            + ": 517 files rebuilt and checked, the 325 that differ from the US release installed next to it (about 4 GB)")
            if m == "add":
                does.append("the game's program is kept as it is (it is not built again)")
            if self.will_have_both():
                does.append("the game starts with " + ("the undub" if self.start_version.get() == "undub" else "the US release")
                            + " (PC settings > Game version changes it)")
        if m == "remove":
            other = (self.status or {}).get("overlay_version", "second version")
            does += [f"the {other} version is deleted from {self.target()} (about 4 GB)", "the game, its data, saves and settings stay"]
        if m == "repair":
            does += [f"the game data in {self.target()} is checked against the disc image (complete files are kept)",
                     "the game's program is built again and test-started", "the second version, saves and settings stay"]
        if m == "new" and self.shortcut.get():
            does.append("a start-menu entry is added" if eng.WINDOWS else "an entry in the applications menu is added")
        self.text("\n".join(f"{NOTE} {d}" for d in does))
        self.text("Nothing is downloaded. You can stop at any time; installing again continues where it stopped.", "Grey.TLabel")
        self.text("The same with the command line:", pady=(6, 2))
        self.copyable(self.command_line(), 3)

    def page_uninstall(self):
        self.heading("Uninstall")
        t = self.target()
        self.text(f"An installation of the port is one folder, {t}: the game, its data and the settings file are all in "
                  "it. Uninstalling is deleting that folder. Nothing else was installed, except the start-menu entry "
                  "if you asked for one (it is removed as well).")
        self.text(f"Your save games are not in the folder and stay: {save_dir()} (in {user_dir()}, with the "
                  "controller bindings and the shader caches). Delete that folder yourself if you want them gone.")
        self.text("You can also just delete the folder yourself.", "Grey.TLabel")

    def leave_summary(self, go):
        if self.mode.get() == "uninstall":
            if not messagebox.askyesno("Uninstall", f"Delete {self.target()} and everything in it?\n\nSaves are kept.", parent=self):
                return
        go()

    # ---------------------------------------------------------------- 8. Install
    def page_install(self):
        m = self.mode.get()
        self.heading({"new": "Installing", "add": "Adding the other version", "remove": "Removing the second version",
                      "repair": "Repairing", "uninstall": "Uninstalling"}[m])
        self.next_button.configure(state="disabled")
        self.back_button.configure(state="disabled")
        self.phase_frame = ttk.Frame(self.body)
        self.phase_frame.pack(fill="x", pady=(0, 6))
        self.phase_rows = {}
        self.bar = ttk.Progressbar(self.body, maximum=1000)
        self.bar.pack(fill="x", pady=(0, 4))
        self.install_status = self.text("Starting...", pady=(0, 6))
        logrow = ttk.Frame(self.body)
        logrow.pack(fill="both", expand=True)
        scroll = ttk.Scrollbar(logrow, orient="vertical")
        scroll.pack(side="right", fill="y")
        self.log = tk.Text(logrow, height=10, width=80, font=self.mono, relief="solid", borderwidth=1, wrap="word",
                           padx=6, pady=4, yscrollcommand=scroll.set)
        self.log.pack(side="left", fill="both", expand=True)
        scroll.configure(command=self.log.yview)
        self.after_row = ttk.Frame(self.body)
        self.after_row.pack(fill="x", pady=(6, 0))
        ttk.Button(self.after_row, text="Copy the log", command=self.copy_log).pack(side="left")
        self.errors = []
        self.phase_now = None
        if m == "uninstall":
            self.run_uninstall()
            return
        args, key = self.engine_args()
        self.cancel_file = eng.CancelFile()
        args += ["--cancel-file", str(self.cancel_file.path)]
        self.busy = True
        self.started = time.monotonic()
        self.say("$ " + self.command_line())
        self.proc = self.engine.start(args, key, lambda e: self.messages.put(("event", e)),
                                      lambda c: self.messages.put(("exit", c)))

    def say(self, text):
        if getattr(self, "log", None) is None or not self.log.winfo_exists():
            return
        self.log.insert("end", text.rstrip("\n") + "\n")
        self.log.see("end")

    def copy_log(self):
        self.clipboard_clear()
        self.clipboard_append(self.log.get("1.0", "end"))

    def install_status_set(self, text, good):
        if getattr(self, "install_status", None) is not None and self.install_status.winfo_exists():
            self.set_result(self.install_status, text, good)

    def on_event(self, e):
        t = e.get("t")
        if t == "say":
            self.say(e.get("text", ""))
        elif t == "plan":
            for child in self.phase_frame.winfo_children():
                child.destroy()
            self.phase_rows = {}
            for p in e.get("phases", []):
                row = ttk.Frame(self.phase_frame)
                row.pack(anchor="w")
                mark = ttk.Label(row, text="  ", width=3)
                mark.pack(side="left")
                label = ttk.Label(row, text=p["title"], style="Step.TLabel", padding=0)
                label.pack(side="left")
                self.phase_rows[p["id"]] = (mark, label)
        elif t == "phase":
            if self.phase_now in self.phase_rows:
                mark, label = self.phase_rows[self.phase_now]
                mark.configure(text=OK, style="Good.TLabel")
                label.configure(style="TLabel")
            self.phase_now = e.get("id")
            if self.phase_now in self.phase_rows:
                mark, label = self.phase_rows[self.phase_now]
                mark.configure(text=">", style="TLabel")
                label.configure(style="Now.TLabel")
            self.phase_title = e.get("title", "")
            self.bar.configure(value=0)
            self.install_status_set(f"Step {e.get('n')} of {e.get('of')}: {self.phase_title}", None)
            self.say(f"[{e.get('n')}/{e.get('of')}] {self.phase_title}")
        elif t == "progress":
            done, total = e.get("done", 0), e.get("total", 0) or 1
            self.bar.configure(value=int(1000 * done / total))
            unit = e.get("unit")
            amount = (f"{done / 1e6:,.0f} of {total / 1e6:,.0f} MB" if unit == "bytes" else f"{int(done)} of {int(total)}")
            eta = e.get("eta", -1)
            left = "" if eta is None or eta < 0 else f", about {self.duration(eta)} left"
            item = (e.get("item") or "").rsplit("/", 1)[-1]
            self.install_status_set(f"{getattr(self, 'phase_title', '')}: {amount}{left}\n{item}", None)
        elif t == "error":
            self.errors.append(e)
            self.say("ERROR: " + e.get("text", ""))
        elif t == "warning":
            self.say("WARNING: " + e.get("text", ""))
        elif t == "done":
            self.result = e
        elif t == "cancelled":
            self.say("Stopped.")

    @staticmethod
    def duration(s):
        s = int(s + 0.5)
        return f"{s // 60} min {s % 60:02d} s" if s >= 60 else f"{s} s"

    def on_exit(self, code):
        self.busy = False
        self.proc = None
        if self.cancel_file:
            self.cancel_file.remove()
            self.cancel_file = None
        self.cancel_button.configure(state="normal")
        if code == 0:
            self.cancel_button.configure(state="disabled")
            if self.phase_now in self.phase_rows:
                mark, label = self.phase_rows[self.phase_now]
                mark.configure(text=OK, style="Good.TLabel")
                label.configure(style="TLabel")
            self.bar.configure(value=1000)
            self.installed = True
            notes = []
            if self.mode.get() == "new" and self.shortcut.get():
                try:
                    exe = Path(self.target()) / EXE
                    notes.append(f"Start-menu entry: {eng.make_shortcut(self.target(), exe)}")
                except OSError as err:
                    notes.append(f"The start-menu entry could not be made: {err}")
            for n in notes:
                self.say(n)
            took = self.duration(time.monotonic() - self.started)
            self.install_status_set(f"Done in {took}.", True)
            self.next_button.configure(state="normal", text="Next")
            self.back_button.configure(state="disabled")
            self.show(DONE)
            return
        if code == 3:
            self.install_status_set("Stopped. What was written is kept: Install again (Back, then Install) continues from there.", None)
        else:
            errs = self.errors
            code_ = errs[0].get("code") if errs else ""
            text = errs[-1].get("text", "") if errs else f"swv-install ended with exit code {code}."
            hint = HINTS.get(code_, "")
            self.install_status_set(f"It did not work: {text}" + (f"\n\nWhat to do: {hint}" if hint else "")
                                    + "\n\nWhat was written stays; installing again continues from there.", False)
        self.back_button.configure(state="normal", command=lambda: self.show(SUMMARY))
        self.next_button.configure(state="disabled")
        self.fit()

    def run_uninstall(self):
        target = Path(self.target())

        def job():
            removed = eng.remove_shortcuts(target)
            if not (target / "sakurawars5.ini").is_file() or not (target / ".swv-install").is_dir():
                raise RuntimeError(f"{target} does not look like an installation (no sakurawars5.ini and .swv-install): not deleted")
            shutil.rmtree(target)
            return removed

        def done(result, error):
            self.cancel_button.configure(state="normal")
            if error:
                self.install_status_set(error, False)
                self.back_button.configure(state="normal", command=lambda: self.show(SUMMARY))
                return
            for p in result:
                self.say(f"removed {p}")
            self.say(f"deleted {target}")
            self.installed = True
            self.result = {"uninstalled": True}
            self.show(DONE)
        self.install_status_set(f"Deleting {target}...", None)
        self.work(job, done)

    # ---------------------------------------------------------------- 9. Done
    def page_done(self):
        m = self.mode.get()
        t = Path(self.target())
        self.next_button.configure(text="Close")
        self.back_button.configure(state="disabled")
        if m == "uninstall":
            self.heading("Uninstalled", f"{t} was deleted. Your save games are still in {save_dir()}.")
            return
        if m == "remove":
            self.heading("Removed", f"The second version was removed from {t}. The game, saves and settings are as they were.")
        else:
            self.heading("Ready to play" if m != "add" else "Added", f"The game is in {t}.")
        exe = t / EXE
        row = ttk.Frame(self.body)
        row.pack(anchor="w", pady=(0, 10))
        ttk.Button(row, text="Start the game", command=lambda: eng.start_game(t, exe)).pack(side="left", padx=(0, 8))
        ttk.Button(row, text="Open the folder", command=lambda: eng.open_folder(t)).pack(side="left", padx=(0, 8))
        if (t / "README.txt").is_file():
            ttk.Button(row, text="Read the README", command=lambda: eng.open_folder(t / "README.txt")).pack(side="left")
        lines = [
            f"Saves: {save_dir()} (the same save works with both game versions). Controller bindings and shader "
            f"caches are next to it, in {user_dir()}.",
            f"Settings: {t / 'sakurawars5.ini'}. In the game, F1 (or Backspace, or the gamepad's Guide button) opens "
            "the PC settings: display, sound, and \"Game version\" (US release / undub) when both are installed.",
            "Controls: keyboard and mouse, or a gamepad, act as the Wii Remote and Nunchuk. Space or the left mouse "
            "button = A, X or the right button = B, W A S D = stick, arrow keys = D-pad, Enter = +, Tab = -, F11 = "
            "fullscreen. CONTROLS.md in the folder has all of them.",
            "The folder also has README.txt, OPTIONS.md (the settings and command-line options) and DEVIATIONS.md "
            "(where the port differs from the Wii game).",
            "To add the undub (or the other version) later, or to repair, run this installer again.",
            "Problems: please report them at https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port/-/issues, with sakurawars5.log (next to the game; it is written at every "
            "start) and, for the installation, install.log from the folder.",
        ]
        for line in lines:
            self.text(line)

    # ---------------------------------------------------------------- automatic tests
    def selftest(self, script):
        driver = Driver(self)

        def run():
            ns = {"app": self, "t": driver, "eng": eng, "Path": Path, "STEPS": STEPS}
            ns.update({name: value for name, value in globals().items() if name.isupper()})
            try:
                with open(script, encoding="utf-8") as f:
                    code = compile(f.read(), script, "exec")
                exec(code, ns)
                driver.log("selftest: done")
                driver.result = 0
            except BaseException as e:   # noqa
                import traceback
                driver.log("selftest: FAILED\n" + traceback.format_exc())
                driver.result = 1
            self.after(0, lambda: (self.destroy(), None))
        threading.Thread(target=run, daemon=True).start()
        return driver


class Driver:
    """What a --selftest script uses: runs things on the window's thread, waits, takes screenshots."""

    def __init__(self, app):
        self.app = app
        self.result = 1
        self.shots = Path(os.environ.get("SWV_SELFTEST_SHOTS") or ".")
        self.logfile = os.environ.get("SWV_SELFTEST_LOG")

    def do(self, fn):
        box, ev = {}, threading.Event()

        def call():
            try:
                box["v"] = fn()
            except BaseException as e:   # noqa
                box["e"] = e
            ev.set()
        self.app.after(0, call)
        if not ev.wait(120):
            raise TimeoutError("the window did not answer")
        if "e" in box:
            raise box["e"]
        return box.get("v")

    def wait(self, cond, timeout=900, what=""):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if self.do(cond):
                return
            time.sleep(0.2)
        raise TimeoutError(f"waited {timeout} s for {what or cond}")

    def idle(self, timeout=900):
        self.wait(lambda: not self.app.busy, timeout, "the window to be idle")
        time.sleep(0.3)

    def log(self, text):
        line = time.strftime("%H:%M:%S ") + text
        print(line, flush=True)
        if self.logfile:
            with open(self.logfile, "a", encoding="utf-8") as f:
                f.write(line + "\n")

    def shot(self, name):
        self.do(lambda: self.app.update())
        time.sleep(0.4)
        self.do(lambda: self.app.update())
        self.shots.mkdir(parents=True, exist_ok=True)
        out = self.shots / f"{name}.png"
        if not eng.WINDOWS and shutil.which("import"):
            frame = self.do(lambda: self.app.wm_frame())
            import subprocess
            subprocess.run(["import", "-window", str(frame), str(out)], check=False)
        else:
            # under Wine: a program outside takes the screenshot (request file -> done file)
            req = self.shots / "shot-request.txt"
            req.write_text(name, encoding="utf-8")
            end = time.monotonic() + 30
            while req.exists() and time.monotonic() < end:
                time.sleep(0.2)
        self.log(f"shot {out}")


def main():
    ap = argparse.ArgumentParser(description="Sakura Wars V PC port: the installer's window")
    ap.add_argument("--engine", help="swv-install program (default: the one next to the gui folder)")
    ap.add_argument("--payload", help="payload folder (default: the engine's own)")
    ap.add_argument("--selftest", help="a Python script that drives the window (tests)")
    a = ap.parse_args()
    if eng.WINDOWS:
        try:
            import ctypes
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (OSError, AttributeError):
            pass
    app = App(eng.Engine(a.engine, a.payload))
    driver = app.selftest(a.selftest) if a.selftest else None
    app.mainloop()
    return driver.result if driver else 0


if __name__ == "__main__":
    sys.exit(main())
