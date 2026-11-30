# The installer: the release artifact

Requirement (project decision): *"the artifact that actually gets released should instead be an installer that
builds the game binary itself, given the wii disc image (either .wbfs or .iso)"*.

Intent: a release contains none of the game's executable code and none of its data. Everything that derives
from the game comes from the user's own disc at install time.

**Current state (2026-11-29).** A release is two programs and a checksum file (`docs/release.md`):
`SakuraWarsV-setup-VERSION-windows-x64.exe` (one self-extracting program, section 7, "The Windows package: one
program") and `SakuraWarsV-setup-VERSION-x86_64.AppImage` (section 7, "The AppImage"), plus `SHA256SUMS`. Both
start the graphical installer (section 7) when started without arguments, and are the command-line installer
`swv-install` with arguments. The Wii common key is asked for and never included (section 3). The undub can be
installed with the game or added later, from an undub image or made from the PS2 disc 2 (with the Japanese PS2
release as an option). Tested: Linux on the Arch development machine only; Windows under Wine and on one real
Windows PC (NVIDIA Quadro T2000: the installer works and the game runs). Not tried on real Windows: SmartScreen
and antivirus behaviour on other machines, a non-ASCII user profile, other GPUs and Windows installations.

This file was written design first; the choices below were then implemented in `installer/`. The "Results"
sections are dated records of what was measured at that time; their tables name artifacts of the day (an earlier
`.tar.xz` Linux folder and `.zip` Windows folder, which `package.py` now makes only with `--tarball` / `--zip`),
and their "not run" lists are as of that session.

## 1. What a release contains, and what is derived at install time

The port has three parts:

| Part | What | In the installer? |
|---|---|---|
| (a) platform | our platform layers (`platform/`, `src/main`), aurora, Dawn, SDL, ... (our code and open source) | **shipped prebuilt** (objects on Linux, a linked host exe + DLL on Windows) |
| (b) game code | the decomp's `src/auto`, `src/auto_data`, `src/Izumi` compiled for i686: 635 TUs (523 decomp sources as they are, 108 rewritten by `tools/pc_xform.py`, the generated thunks, two layout checks of the port and `swv_snd_tables.c`, which holds the sound envelope table of an asset include). `payload/tus.txt` has 636 lines because its first line is a comment | **compiled on the user's machine** from shipped *source* (see the policy question below) |
| (c) game data | the disc's `files/` tree (5.9 GB) | **extracted from the user's disc** |
| (d) dol-derived build inputs | 10 asset includes (`assets/*.inc`: seven loading-screen TPLs and two more TPLs, 58,656 bytes of the dol's `.data`, and the 512-byte envelope attack table of the sound library from `.rodata`) that three game TUs `#include` | **generated from the user's `main.dol`** at install time |

What the PC game build takes from the original executable was established from the build's own dependency
records (`ninja -t deps` of the `swv_game` target, and again by `package.py` with the preprocessor): the
decomp's game sources and headers, the port's compat headers, clang's `stddef.h`, and exactly **10 files under
`build/SAKENS/include/assets/`**. Nothing from `orig/`, no data objects, no other dtk output. Those 10 files are byte ranges of `main.dol` (address and size
of 10 symbols, listed in the decomp's `config/SAKENS/config.yml` `extract:` section and `symbols.txt`), written
as comma-separated hex. The installer reproduces them itself from the dol (no dtk needed); the output was
compared byte for byte with dtk's.

Install steps: identify the disc → check free space and the toolchain → extract `main.dol`, verify its SHA-1 →
extract `files/` to `DEST/data/files` → write the 10 asset includes → compile the game TUs → link → write
`sakurawars5.ini` → verify (boot the result headless, with `--user-dir` in the build directory so that the test run
leaves the player's per-user folder alone) → remove the build directory.

### Options considered for the game code

1. **Ship the decomp source (pinned snapshot inside the installer), compile at install** — chosen.
   Works offline, one artifact, reproducible input. The snapshot is the dependency closure only (sources +
   the headers the build actually reads), with `tools/pc_xform.py` and `tools/ldscript_aliases.py` already
   applied at packaging time (their input is decomp source only), so no Python is needed on the user's machine.
2. Fetch a pinned commit of the public decomp repository at install time. Keeps the source out of the
   artifact, but needs the network and a git/HTTP client, breaks if the repository moves, and the result is
   the same bytes on the user's disk. Could be added as an alternative source later (`payload/src` is just a
   directory); not implemented.
3. Ship compiled game objects. Rejected: that *is* the game's executable code.
4. Recompile from the dol (static recompilation of the PPC code at install time). A different project.

### Policy question: is shipping the decomp *source* within the intent?

Reported, not decided here:

- The source is a reconstruction (matching decompilation) that the user already publishes; it is not a copy of
  bytes of the original. But it is functionally the game's program, and it carries data that exists verbatim in
  the dol as C initialisers: **about 240 kB of initialised data objects** in the compiled game (292,647 bytes
  in 9,923 symbols, minus the 59,168 bytes that come from the asset includes), plus ~16 kB of string literals
  (debug/log text, file names, a few UI strings) and compiler constant pools. The largest source-embedded
  objects are tables, not media: `GnkMsSoundBankTable` (4.6 kB), `lbl_803D2EC8` (4.1 kB), `lbl_803C3628`
  (3.6 kB), `AmvPlacePosTable` (2.5 kB), script command tables (pointers + names). Only 17 objects that are
  not asset includes are 1 kB or larger (35 kB together). No picture, sound or text asset of the disc is in
  the source; the only image data in the dol (the 9 TPLs) is exactly what the installer takes from the user's dol.
- Could the source-embedded tables be pulled from the user's dol instead? Technically yes for plain data
  (every object has an address and size in `symbols.txt`; the installer already has the mechanism: one more
  line in `payload/assets.txt` and an `#include` in the source). Not for tables that contain pointers
  (command tables, vtables: they need relocation to PC addresses and are program structure, not content).
  It needs per-table edits in the decomp (`#ifdef TARGET_PC` include instead of the initialiser) and a decision
  on where to stop (the float constants? the strings?). If the policy is "no verbatim dol bytes in the
  release", the candidates are the plain numeric tables; the list can be generated from the object files.
- If shipping the source in the artifact is not acceptable at all, option 2 (fetch at install) changes where
  the bytes come from, not what the user ends up compiling.

## 2. Toolchain on the user's machine

The game TUs include no system headers (only clang's own `stddef.h`), so compiling needs clang and nothing
else. Linking is the problem.

### Windows: host exe + game DLL — chosen

Constraint: the Microsoft CRT/SDK import and static libraries (the xwin splat) are not redistributable, so the
user-side link must not need them.

| Option | Verdict |
|---|---|
| Final link on the user's machine against CRT libs | needs `libcmt.lib`, `libucrt.lib`, `libcpmt.lib`, SDK import libs: not ours to ship |
| mingw-w64 CRT + clang's mingw target for everything | the platform part cannot be MinGW (Dawn has no MinGW support, `docs/windows_build.md`); mixing a MinGW-linked final exe with MSVC-ABI static-CRT objects does not link |
| UCRT import libs generated with `llvm-dlltool` from the system DLLs | covers the dynamic CRT only; the static startup code and the C++ library objects the platform part needs are still in non-redistributable libs |
| **Split: prebuilt `sakurawars5.exe` (platform, aurora, static CRT, fully linked by us) + `swvgame.dll` (the game, linked by the user)** | **chosen** |
| The reverse split (prebuilt `platform.dll`, user-linked game exe with a custom entry point) | equivalent; rejected because the process start-up (CRT, argv, console) would no longer be the standard one |

How the split works:

- `sakurawars5.exe` is linked at packaging time from the same objects as the monolithic build, without the
  game, and **exports** every symbol the game objects need from outside (about 370: the SDK surface our
  platform layers implement, and the C library/compiler helper functions the game calls: `memcpy`, `sprintf`,
  `__aulldiv`, `__chkstk`, ...). Everything Microsoft-derived is inside that linked image, as in any program.
- The installer ships `sakurawars5.lib`, the **import library of our own exe** (generated from our `.def`),
  and the user-side link is `lld-link /dll /noentry /nodefaultlib` of the game objects against it. No CRT, no
  SDK library.
- The host needs about 35 symbols of the game (`swv_game_main`, what the dev options poke at, and the sound envelope
  table `swv_snd_attack_table_be`, `docs/sound.md`). It imports them
  from `swvgame.dll` through an import library made from a `.def` at packaging time (circular imports between
  an exe and a DLL are normal on Windows).
- **Data and function addresses across the boundary** go through the import address table without touching
  any source in the tree: a generated force-included header defines `#define gSlgWork (*_imp__gSlgWork)` for
  each of the symbols the host takes from the game (36 in the first release), so `extern T gSlgWork;` declares the IAT slot
  (`__imp__gSlgWork`) and every use dereferences it. Functions are treated the same way, so that the function
  pointer comparisons of the autoplay (`state == &SysMainMenu_State3`) see the real address and not an import
  thunk. For that to be a declaration, a function prototype needs the `extern` keyword
  (`void F(void*);` would become the *definition* of a pointer variable): `package.py` compiles **copies** of
  the host sources in which `extern` is added to the prototypes of game functions (today
  `dev_autobattle.cpp`, `dev_cheats.cpp`), and fails if a host object still defines an `__imp__` slot or refers
  to a game symbol directly. Cleaner, later: one header in `src/main` that declares the game symbols the host
  uses, with an import macro. The game side has the same kind of header (`payload/win/swv_host_imports.h`) for
  the 3 data objects it takes from the host (`GXNtsc480IntDf` & co.); the fourth, `lbl_803C9750`
  (`__ptmf_null`, 16 zero bytes), is defined again in the DLL's stub.
- The host's import library for `swvgame.dll` is made with `llvm-dlltool` from the list of names (the DLL does
  not exist at packaging time); the DLL's exports come from `payload/win/swvgame.def`.
- A trap found on the way: `lld-link` matches an export name it does not know yet against C++ names, so the
  export `floor` was bound to `?floor@@YAOO@Z` (the `long double` overload) instead of the C function. Naming
  the CRT libraries explicitly on the host link line fixes it, and `package.py` checks the import library for
  every C name the game needs.
- The game objects are compiled with `/GS-` and `/Zc:threadSafeInit-` (no security cookie, no
  thread-safe-statics runtime: both would need CRT data in the DLL; mwcc had neither).
- Static constructors: the game's 124 `.CRT$XCU` entries are no longer run by a CRT. A small stub linked into
  the DLL (`installer/win/game_stub.c`) exports `swv_game_run_ctors()`, and a glue object in the host
  (`installer/win/host_glue.c`) calls it from the host's own `.CRT$XCU` table, right after the constructors of
  `src/main` and before those of the platform libraries: the position the game's constructors have in the
  monolithic link. MEM1/MEM2 are mapped before either (`.CRT$XCA00101`).
- `swvgame.dll` is linked at a fixed preferred base (0x10000000, relocatable if taken), away from MEM1/MEM2.

Compiler: the installer bundles `clang.exe` and `lld-link.exe` from the official LLVM release (Apache-2.0 with
LLVM exception; statically linked, no runtime needed) and the ~10 builtin headers used. That is 190 MB
unpacked. Pinning the compiler also makes the game objects deterministic, which the verification uses.

### Linux: system clang, prebuilt platform object — chosen

| Option | Verdict |
|---|---|
| **Require the distribution's `clang` and the 32-bit C/C++ link environment** | **chosen**: the user needs 32-bit runtime packages anyway (Vulkan driver, SDL3); a preflight test link reports what is missing with the package names for Arch, Debian/Ubuntu and Fedora |
| Bundle clang + lld for Linux | +200 MB; still needs the 32-bit crt objects and libstdc++/libgcc link files unless we also ship generated stub libraries and our own start files (what zig does). Possible later; not needed to meet the requirement |

The platform part is shipped as **two relocatable objects** made with `ld.lld -r`, debug info stripped:
`swv_main.o` (`src/main`) and `swv_platform.o` (the platform layers, aurora, Dawn and the other static
libraries, only the archive members that the game or `src/main` need, plus the members of the static C++
runtime they need: 30.0 MB instead of 890 MB of archives).
Two, so that the user-side link has the input order of the developer build (`src/main`, game, libraries) and
with it the same static-initialiser order. The user-side link is `clang -m32 -no-pie -Wl,--no-undefined
swv_main.o <game objects> swv_platform.o` + the shared libraries by soname (`-l:libSDL3.so.0` ...), so no
`-dev` symlink packages for SDL3/zlib/zstd/libpng/FreeType are needed, and no C++ library at all (it is inside
`swv_platform.o`).

The platform object is compiled against the release machine's glibc and libstdc++ headers. What that means for
other distributions, what was done about it and what is left: "glibc / libstdc++ baseline" below. The game
objects depend on the user's clang version; they are verified by running, not by hash.

## 3. Reading the disc

| Candidate | Verdict |
|---|---|
| `nod` (Rust; what dtk and aurora use; ISO/WBFS/CISO/WIA/RVZ/GCZ/NFS) | best format coverage; needs a Rust toolchain for both targets at packaging time (not available for Windows here) and adds ~2 MB. Worth switching to if RVZ support is wanted |
| `dtk disc extract` (bundled binary) | dtk is MIT/Apache and has Windows/Linux builds, but it is a second 10 MB program per platform for one step, and its output layout/log are not ours to control |
| wit (GPL-2) | licence + another bundled binary |
| **Own reader in the installer** (`installer/src/disc.c`, ~500 lines of C) | **chosen**: ISO, WBFS and CISO; Wii partition decryption (AES-128-CBC), FST walk. No dependency |

Formats: `.iso` (plain), `.wbfs` (single file or split `.wbfs` + `.wbf1`...), `.ciso`. **Not** `.rvz`/`.wia`/`.gcz`/
`.nkit`: the installer names Dolphin's "Convert File... → ISO" as the way to convert them.

### The Wii common key: asked from the user, not included

A Wii disc image is encrypted: the data partition's title key is stored encrypted with the Wii common key (16
bytes), so no image can be read without it. Decision (user): **the installer does not contain the key and asks
for it**, as `fix_alignment.py` of the undub kit does. The key is in no file of this repository, of the
artifacts, of the logs or of the test scripts: not as bytes, not as text, not in a derivable form.

- Sources, first one that is given: `--common-key HEX32`; `--common-key-file PATH` (a file of exactly 16 bytes,
  or text with 32 hex digits); the environment variable `WII_COMMON_KEY` (32 hex digits; the same name the
  undub kit uses); a file `common-key.bin` (16 bytes) or `common-key.txt` (32 hex digits) in the folder of the
  installer program; otherwise, when the input is a terminal or console, a prompt (hex digits, a file path, or
  `b` for a file dialog; the terminal's echo is switched off for it). Hex text may carry blanks, `, : ; -` and
  `0x` prefixes. Without any of these and without a terminal the installer stops with exit code 1 and the list
  of ways to give the key. There is no established file convention among Wii tools (they embed the key or use
  their own `keys.bin` / `key.bin`); the two names were chosen to say what the file is.
- A source that is given but wrong ends the run with a message that names the source, never the value.
- Check before any work: `installer/src/key_fingerprint.h` holds the SHA-256 of the key, and what the user gives
  is compared with it. A hash of a 128-bit secret is not the key and the key cannot be computed from it; it
  only answers "is this the key?". The proof stays the disc: `disc_unlock` requires the partition's boot
  header to decrypt to the disc's game ID, and `main.dol` must have the expected SHA-1.
- The key is used to decrypt the title key and then cleared. It is not stored (a later run needs it again; the
  file next to the installer is the way not to be asked), not printed, not written to `install.log` or
  `DEST/.swv-install`. `--common-key` is blanked in the argument vector and `WII_COMMON_KEY` is removed from
  the installer's environment before the compiler and the game are started. The key on a command line can
  still end up in the shell's history: the file and prompt forms avoid that.
- What does not need the key: reporting a wrong game or a non-Wii file (the disc header is not encrypted), and
  an image whose partition is stored unencrypted (header byte 0x61 set; no normal dump). Every supported
  normal input (`.iso`, `.wbfs`, `.ciso`) needs it, `--check-disc` and `--data DIR` included, because
  `main.dol` is read from the image in every case. Input without an image (an extracted `files` folder plus
  `main.dol`) is not implemented.
- `installer/keyscan.py` proves the absence without knowing the key: `installer/src/keyscan.c` hashes every
  16-byte window of every file, and every text spelling of 16 bytes (hex with the usual separators and
  prefixes also as UTF-16, decimal lists, base64), and compares with the fingerprint. `keyscan.py tree` scans
  the tracked and untracked-not-ignored files, `keyscan.py history` every object of the git object store and
  names the commits, `keyscan.py paths ...` any files. Each run first tests the scanner on a random 16-byte
  value in 15 spellings. `package.py` runs the scan over the staged tree and the packed archive and refuses
  to finish on a hit. The same scanner runs twice more with the fingerprints of the sound envelope table of
  `main.dol` (`SND_TABLE_SHA256_16`: its first 16 bytes big-endian and little-endian), the one dol table the
  port's code uses outside the game objects (`docs/sound.md`, "Envelope tables"); with real asset includes
  `package.py` first checks that the fingerprints belong to the include.

### Which discs are accepted

- Game ID must be `SAKENS` (US release, "Sakura Wars: So Long, My Love"). Anything else is refused with a
  message that says what was found and what is supported (another region's release is a different program
  and cannot work with this decomp; a GameCube image, a non-image file and RVZ/WIA/GCZ/archives each get their
  own message).
- `main.dol` with SHA-1 `bcac2ab28662d7cb7460a520d5e90cf8e5d4aa60` (the dol the decomp matches): accepted.
- **Modified data, original dol**: accepted. The file list is compared with the retail one (a SHA-1 over
  path + size of all 3,384 files); a difference is reported as a note and the data is used as it is.
- **Modified dol**: accepted *with a prominent warning* if the dol has the original size and the byte ranges
  the build takes from it (the 10 asset includes, SHA-1 over them in `manifest.txt`: `assets_sha1`) are the
  original bytes. Then the build is bit-for-bit the one from a retail image, and the warning says that the
  mod's code changes are not part of the PC game. Otherwise (other revision, shifted layout, bad dump): refused.
  `allow_modified_dol=0` in `payload/manifest.txt` turns this into a refusal.

  This rule exists because of a finding: **the undub image is not a data-only mod.** Its `main.dol` (SHA-1
  `5fd99ac8...`) differs from the original in 100 bytes: `dolpatch.py` of the undub kit adds a 116-byte draw
  routine for movie subtitles in `.init` padding and points one vtable slot at it. The installer knows that hash
  and names the patch (`known_dol.<sha1>=` in the manifest; a known patch gets a note instead of the warning).
  The port has that routine under `TARGET_PC` since session 10 (`GnuMovie_Phase3Pre`, enabled when the movie
  text table of `firstread.bin` has text), so the undub image is supported: see "The undub image" below.
- Tested: the installer builds from the undub image the same game objects as from the retail image (same
  SHA-256), and its extraction is byte-identical to `dtk disc extract` of the same image. The crash of the
  installed game at the start of the first battle with that data was a defect of the undub image (the Wii
  program crashes at the same instruction); the port now repairs the data when reading it, see below.

### The undub image (sakura-wars-v-wii-undub; first kit ISO SHA-1 `6b6a95e9...`, corrected `bc8462d8...`, current `b9fbf3bd...` or, made with the Japanese PS2 release as well, `e84946a9...`)

Supported. What differs from the retail image and what the port does about it (details: `docs/bringup.md`,
"Session 10 — undub"):

- 328 data files differ (113 movies, `vl0.afs` / `vl1.afs`, 213 script / text / battle files) and `main.dol`.
  Same formats as retail (Sofdec with 48 kHz stereo ADX, ADX v4 voices); nothing for the installer to do.
  (Current image `b9fbf3bd...`: 323 data files, 108 movies. Five movies are the retail files again: the
  battle-tutorial clips mv2604/2606/2607/2618, which showed a PlayStation controller in the older undub images,
  and mv3320. `main.dol` is the same as in the older images, so the installer's known-dol entry still applies.
  Image `e84946a9...` (the undub kit run with `--jpn-disc`): one more changed movie, mv3320 = the Wii picture
  with the sound track of the Japanese PS2 release (ADX 48 kHz instead of the Wii's 44.1 kHz, 58 packs longer);
  same `main.dol`, same file names, so nothing changes for the installer: it recognises the image by `main.dol`,
  and the file-list hash only produces the "data is modified" note it already gives for every undub image.)
- The dol patch (movie subtitles) is covered by the port's own code, switched on by the data (subtitle text
  present in `firstread.bin`), not by the installer: the same binary draws no subtitles with retail data.
- 42 of the image's files (24 `slg_garden_*.gdr`, 15 `slg_infomation_*.arm`, 3 LONGDAY `*.bf1`) have chunks off
  the 16-byte grid the game requires, a defect of the undub's rename pass. On the Wii this crashes at the start
  of every battle. The PC game repairs these files in memory when it reads them (`platform/cri/src/
  chunk_repair.cpp`, `docs/deviations/README.md` entry 5); the installed data stays as it is on the image. An
  undub image built after the fix in the undub's `namefix.py` needs no repair and works the same way.

### Two game versions in one installation (session 13)

`swv-install --disc IMAGE --undub-disc IMAGE2 --dest DIR` (or `--disc` twice; the names do not assign roles).
What the game does with the result is in [options.md](options.md), "B.2 Game version".

- **Identification.** Each image is identified on its own: *US release* = the original `main.dol` and the retail
  file list; *undub* = the known patched `main.dol` (`undub_dol_sha1` in the manifest); anything else is
  "modified data" and can be installed alone, not as one of two versions. Two images of the same version are
  refused. The Wii common key is asked for once per run.
- **Base and overlay.** An installation that exists keeps the data tree it has (`data_version=` in its
  `sakurawars5.ini`); a new one takes the US release as the base when it is given, else the image that is
  given. The base image is extracted completely, as before (`DEST/data/files`). Of the other image only the
  files that differ go to `DEST/data/undub-files` (or `us-files` when the base is the undub).
- **By content, no built-in list.** Every file of the second image is compared with the base file byte by byte
  (the whole image is read once: about 4 s for 6.3 GB here; the AES path uses AES-NI). Missing or different in
  size counts as different. With the current undub image against the retail disc: 325 files, 4.03 GB (110
  movies, the two voice archives, 213 script, text, texture and table files).
- **The list.** `swv-overlay.txt` in the overlay folder: `version=`, `base=`, one `F SIZE PATH` line per file,
  and `complete=N` as the last line. It is removed before anything is written and written last, after every
  file has been checked by size, so an interrupted run leaves an overlay that the game ignores. Files in the
  folder that are not part of the new list (an older undub image differed in more files) are deleted, because
  the game takes every file it finds there once the overlay is in use.
- **Re-runs.** A file already in the overlay is compared with the image and kept when equal; a missing or
  damaged one is written again. Giving only the second image to an existing installation adds the overlay;
  giving only the base image later keeps an overlay that is there. The lines the game itself writes into
  `sakurawars5.ini` (volumes, display, `game_version=`) are kept.
- **Disk space.** For an existing base tree the comparison runs before the space check, so the exact amount is
  known; for a new installation 4.2 GB are assumed for the second version.
- **`--data DIR`** (an already extracted tree as the base): a file of the second image that is not in that tree
  under the installer's own name counts as different. A tree extracted by another tool keeps the disc's one
  non-ASCII file name (`LONGDAY/POT/POT ….lnk`, a stray Windows shortcut the game never opens) in another
  spelling, so that file lands in the overlay (326 files instead of 325). Harmless.
- **One image only.** US release alone: as before, `data_version=us`, no overlay; the game's "Game version" row
  shows "US Wii release" and is greyed out. Undub alone: the same with `data_version=undub`; the installer says
  that only the undub version is installed and how to add the other.

Tested (session 13, scratch installation, base = the already extracted retail tree through `--data`, so the
full 5.9 GB base extraction was not repeated): both images in one run; the US image alone, then the undub image
alone into the same folder ("this folder already holds the US Wii release data; the image given is the other
version and is added to it"); both with the undub named first (the US release still becomes the base); one
overlay file removed (the game falls back to the US release, logs the file, greys the row out; the next
installer run writes it again, byte-identical); a stray file put into the overlay (removed). The installed
game, built by the installer from the new payload, passes the installer's test run and plays with the undub
selected. **Not run:** an undub-first installation with the undub as the base and `us-files` as the overlay
(same code path with the roles swapped; needs 10 GB), a new two-image installation without `--data`, and
anything on Windows.

## 4. User interface

`swv-install --disc PATH --dest DIR` (one native program per platform, plain C, no runtime dependencies; the
Linux binary is statically linked).

- Without arguments it asks: on Windows with the standard file-open and folder dialogs, on Linux with
  `zenity`/`kdialog` when present, else by prompt in the terminal. Progress is text (step n/7, per cent, MB/s,
  TU counter).
- The Wii common key is asked for after the image has been identified (section 3, "The Wii common key"): from
  an option, a file, the environment, or by prompt in the terminal; on Windows by prompt in the installer's
  console window, also when it was started by double-click (`b` there opens the file dialog), or without any
  prompt from `common-key.txt` / `common-key.bin` next to `swv-install.exe`.
- Errors say what to do: not a Wii image / unsupported container; wrong game, region or revision; modified dol;
  not enough free space (needs about 6.5 GB: data 5.9 GB + build 0.3 GB); toolchain missing (Linux: which
  packages); a TU failing to compile (log kept in `DEST/install.log`).
- Idempotent: a re-run does only what is missing. Files that exist with the size the disc's file table gives
  are not extracted again (files are written as `.part` and renamed, so an interrupted run leaves no
  half-written file under its final name); objects of an interrupted or `--keep-build` run are reused; the
  link, the settings file and the test run are always redone. After a successful run the build folder
  (`DEST/.swv-install/build`) is deleted, so a later re-run recompiles (10 s to 1 min).
  `--force` redoes everything; `--data DIR` uses an already extracted `files` tree instead of extracting;
  `--keep-build` keeps the objects; `--jobs N`; `--no-verify`; `--check-disc` only identifies the image;
  `--yes` does not ask for confirmation. For development: `--payload DIR`, `--cc PROGRAM`, `--ld PROGRAM`.
  `swv-install --help` lists them all. A support aid: with the environment variable
  `SWV_INSTALL_DUMP_DOL=FILE` set, the image's `main.dol` is also written to FILE.
- Uninstall: delete the folder. Saves live outside it, in the per-user folder (`docs/options.md`, "Where the game
  keeps things"), and the installer says where.
- The window around this program (session 18): section 7.
- `sakurawars5.ini` is written with the absolute path of the data folder (`main.cpp` resolves a relative
  `data=` against the working directory, not the exe). Moving the folder means editing that line or re-running
  the installer, which the README says.

## 5. Verification

- Before: disc ID, dol SHA-1 (or the rule for modified dols above); after extraction: every file's size against
  the disc's file table.
- After the link the installer runs the installed game, `sakurawars5 --null --frames 600` (Dawn's null backend,
  dummy audio, a private save directory that is deleted again), and requires exit code 0 and the log line
  `Sound Group [0] is loaded.`, which the game prints after its start-up tasks have read their files from the
  extracted data. That exercises the link, the MEM1/MEM2 mapping, the data root and ~600 frames of game code.
  The game needs a window system even with the null backend (aurora creates an SDL window; SDL's dummy video
  driver is rejected), so its window can appear for a few seconds, and on Linux without `DISPLAY` /
  `WAYLAND_DISPLAY` (ssh) the test run is skipped with a note instead of failing. A hidden-window option in
  `main.cpp` would make the check invisible; not done.
- Windows (pinned compiler): the SHA-256 over all game objects is compared with the value recorded at packaging
  time. The game TUs are compiled with `-fno-ident` and `/Brepro`, which makes the objects independent of who
  built the compiler and when: the official LLVM 23.1.5 `clang.exe` under Wine and Arch's `clang-cl` 23.1.5
  cross-compiling on Linux produce **bit-identical** objects (634 of 634), also from a different destination
  path. `package.py` therefore records the hash from its own reference build. A difference at install time is
  reported as a warning with both values (the test run still decides).
- Linux: the objects depend on the user's clang version; the hash is only printed and logged.

## 6. Packaging (developer side)

`installer/package.py linux|windows` builds an artifact in `dist/` from existing build directories, by default
the release builds `build-release-linux/` and `build-release-windows/` of `tools/build_release.sh` ("Release
builds" below). It does not configure or build aurora/Dawn; it reuses their archives. It compiles `swv-install`, recompiles our own
platform TUs without debug info and with `-ffile-prefix-map`, prelinks/links the platform part, snapshots the
decomp dependency closure, runs the xform tools, writes the payload lists, and refuses to finish if game data,
game art or game objects are found in the output (the checks of `tools/package_common.sh` plus a scan for
object files that define game symbols), if any shipped file contains the Wii common key (the scan of
`installer/keyscan.py`, section 3), or if any shipped file, binary or text, contains the home directory of
whoever runs it or their user name as a path component (`/NAME/`, `\NAME\`; also as UTF-16; both are taken
from the environment at run time).

## 7. The graphical installer, and the undub as an add-on (session 18)

Requirement (project decision): *"take inspiration from the gui installer made for this port [Sakura Wars 1], to
create a gui installer for the Sakura Wars V PC port. A key element will be the fact that you need to be able to
install the undub either with the full port, or separately later on (like the English version for the Sakura
Wars 1 PC port)."*

What the Sakura Wars 1 installer does that is taken over: a tkinter wizard (standard library only) with a list of
steps on the left, every page saying in plain words what it is for and what it found; the long work on a worker
thread that reports to the window (`Feed`: say / phase / progress) and can be stopped; failures as copyable text
with what to do next; a Licences button; nothing of the game shipped; re-running is safe and continues; one
download per platform with its own Python; an optional add-on (there the English, here the undub) that can be
installed with the game or later into an installed game, from several sets of the player's own discs.

What is different here: the work is not Python. Disc reading, decryption, extraction, compiling 635 TUs and
linking stay in `swv-install` (plain C), which keeps working on its own. The GUI is a front end that runs it.

### Options considered

| Question | Options | Chosen |
|---|---|---|
| GUI toolkit | tkinter (in every Python, as in SW1); a native Win32 + GTK front end in C (two GUIs); a web page served locally | **tkinter**: one code base, standard library, the reference's look; its Python is shipped (below) |
| GUI <-> engine | reimplement the steps in Python; load the engine as a library; run `swv-install` and read its output | **run `swv-install --porcelain`**: one JSON object per line on stdout (below). The command line and the GUI execute the same code, and a GUI bug cannot corrupt an installation |
| The Wii common key from GUI to engine | command line (blanked, but briefly in `ps`); environment (`/proc/PID/environ`); a temporary file; **stdin** | **`--common-key-stdin`**: the GUI writes the 32 hex digits into the engine's stdin pipe and closes it. Never in an argument, a file, the environment or a log. The GUI holds it in memory only; a key file is passed by path (`--common-key-file`) |
| Cancel | kill the process; a cancel file the engine polls | **`--cancel-file PATH`**: the engine looks for it between files / translation units, stops its compilers, says `cancelled` and exits 3. Everything written so far is in the resumable state of section 4 (files as `.part` + rename, objects as `.tmp` + rename) |
| Undub source (b), "from my discs" | run the patcher's `apply_undub.py` (needs `wit`, packs a 6.8 GB ISO, then the engine reads it again); **port its recipe to write the overlay directly** | **directly**: `payload/undub/swv_undub.py` uses the patcher's own modules and `recipe.json` (vendored, below) and writes the undub's files into `data/undub-files` with `swv-overlay.txt`, the same format the engine writes. No `wit`, no ISO, no second 6 GB of space |
| Getting the patcher into the installer | a copy committed in the port; a git submodule; **a pinned snapshot copied at packaging time** | **snapshot at packaging time**: `package.py --undub-repo DIR --undub-commit REV` takes `patcher/lib/*.py`, `patcher/recipe.json`, `patcher/patches/` and `LICENSE` from that commit (`git archive`, so the working tree's state does not matter) and records the commit in `payload/undub/VERSION.txt` |
| Where (b) runs | in the GUI's process; **as a child of the engine** | **child of the engine**: `swv-install --ps2-disc ISO [--jpn-disc ISO]` runs the bundled Python on `swv_undub.py`, which speaks the same protocol on the same stdout. So the command line can do it too, and a GUI-less install with the undub from discs is one command |
| Linux package | AppImage with Python inside (SW1's way: FUSE, read-only mount; a key file "next to the program" is impossible); **a `.tar.xz` folder with the same Python** | first **`.tar.xz`**; then, decision after session 18, an **AppImage** (now `SakuraWarsV-setup-VERSION-x86_64.AppImage`, below "The AppImage"); the `.tar.xz` only with `package.py --tarball`. The Python is python-build-standalone's relocatable CPython with Tcl/Tk linked in (SW1 uses the same project), so nothing of the system's Python is needed; the game's build still needs the system's clang and 32-bit libraries (Checks page) |
| Windows package | PyInstaller one-file exe (SW1; needs Windows to build); python.org's embeddable zip (has no tkinter); **python-build-standalone's Windows build (has tkinter) in the folder** | **python-build-standalone**, packaged on Linux like everything else; first a zip with `SakuraWarsV-setup.exe` (a 20-line C launcher); since session 20 (decision) **one program**, `SakuraWarsV-setup-VERSION-windows-x64.exe`, below "The Windows package: one program"; the zip only with `package.py --zip` |

### The protocol (`swv-install --porcelain`)

Every line on stdout is one JSON object with a type `t`; nothing else is printed (the human text comes as
`say`). Types: `start` (installer and payload version), `plan` (the phases this run will go through, in order),
`phase` (`id`, `title`), `progress` (`id`, `done`, `total`, `unit` bytes|units, `rate`, `eta` seconds, `item`),
`say` (`text`), `disc` (one identified image: `format`, `id`, `title`, `version` us|undub|custom, `dol_sha1`,
`files`, `bytes`, `stage` header|full, `notes`), `key` (`ok`, `from`), `tools` (`ok`, `cc`, `help`), `status` (an
existing installation, below), `warning`, `error` (`code`, `text`), `cancelled`, `done` (`ok`, `dest`, `exe`,
`seconds`). Error codes the GUI turns into "what to do next": `no-key`, `bad-key`, `not-image`, `wrong-game`,
`modified-dol`, `two-images`, `no-space`, `tools`, `compile`, `link`, `verify`, `write`, `undub`, `not-installed`,
`usage`, `error`. Exit codes: 0 done, 1 error, 3 cancelled.

New sub-commands and options, all usable on their own:

| | |
|---|---|
| `--check-disc --header-only` | identify the image from its unencrypted header (format, game ID, title): no key |
| `--check-key` | is the key given (by any of the usual ways) the Wii common key? (fingerprint) |
| `--check-tools` | the Linux preflight (test link and start of a 32-bit program against the game's libraries) in a temporary folder; on failure the distribution package names |
| `--status --dest DIR` | what an installation has: base version, second version and whether its overlay is complete (every listed file with its size), the program, the payload version that built it, `game_version` |
| `--ps2-disc ISO [--jpn-disc ISO]` | make the undub from the PS2 disc 2 (SLUS-21930) and optionally the Japanese release (SLPM-67009) into the overlay. With `--disc US-IMAGE` in a new installation, or alone for an existing US installation (no Wii image and no key needed then: the Wii-side inputs are the installed files, each checked by SHA-1) |
| `--remove-version` | delete the second version (overlay folder, `overlay=` and `game_version=` in the ini) |
| `--start-version us\|undub` | write `game_version=` (which version the game starts with) |
| `--porcelain`, `--cancel-file PATH`, `--common-key-stdin`, `--python PROGRAM` | for front ends |

**Adding a version later does not rebuild the game.** A successful run writes `DEST/.swv-install/installed.txt`
(payload version, game objects hash, program name). A later run that only adds or removes the second version
(no image of the base version given) skips compiling, linking and the test run when that file names the same
payload and the program is there; otherwise it rebuilds, which needs a disc image (any of the two versions:
the parts of `main.dol` the build uses are the same). "Repair or update" is a run with the base image: data
that is there with the right size is kept, the program is built and checked again.

### The undub made from the discs (`payload/undub/swv_undub.py`)

The patcher's recipe (`patcher/recipe.json`, 517 steps + 1 optional) rebuilds every file the undub changes
from three inputs: the Wii file, the PS2 disc 2 file, a VCDIFF patch; each input with a known SHA-1 and each
result checked against the reference build's SHA-1. `apply_undub.py` gets the Wii files from `wit extract`,
writes the results into that tree and packs an ISO. Here:

- **Wii inputs from the installed base tree** (`data/files`, extracted by the engine and checked by size against
  the disc's file table), checked by the same SHA-1s before the long part starts (`--check`), so a modified or
  undub base is refused with a clear message.
- **The `main.dol` step is skipped**: the PC game has the subtitle routine built in (section 3).
- **Only files that differ** from the base are written, to `data/undub-files`, as `.part` + rename; then files of
  an older overlay that are no longer part of it are deleted; the list `swv-overlay.txt` is written last
  (`version=undub`, `base=us`, `F SIZE PATH`, `complete=N`). An interrupted run leaves no list, so the game does
  not use the half-made overlay; a re-run keeps every file that has its expected SHA-1.
- **The Shift-JIS file name** (the README's caveat: other extractors re-encode the one non-ASCII name, which
  changes the FST and so the ISO hash): no ISO is packed, and that file (a stray Windows shortcut) is not part
  of the recipe, so it does not matter here.
- The movie steps (91 descrambled movies, 17 audio swaps) are the slow part in pure Python; they run in a pool
  of worker processes.
- PS2 disc 2 is recognised by its CRI ROFS volumes (`rofs.py`); the Japanese release by its boot ID and the
  SHA-1 of the one file read from it, as in `apply_undub.py`.

### Page by page

The left column lists the steps; those that do not apply to the chosen task are greyed out.

1. **Checks** — what this computer needs. Linux: the build tools and 32-bit libraries (`--check-tools`; on failure
   the package names for Arch, Debian/Ubuntu, Fedora that the engine already prints, copyable), a display for
   the test run, free space. Windows: nothing to install (compiler bundled), 64-bit Windows, free space.
2. **Task** — *new installation*; or, for an existing installation (folder + Browse, read with `--status`):
   *add the other version* (the undub to a US installation, the US release to an undub installation), *remove the
   second version*, *repair or update* (rebuild after a port update), *uninstall* (explained: it is deleting the
   folder; saves and settings are elsewhere and stay; the start-menu entry is removed too).
3. **Game disc** — the image of the US Wii disc (`.iso`, `.wbfs`, `.ciso`), identified at once from its header (no
   key needed for that): format, game ID, title, or what is wrong (another game or region, a GameCube disc, not
   an image; `.rvz`/`.wia`/`.gcz`/`.nkit` get "convert with Dolphin: right-click > Convert File... > ISO").
4. **Undub** — *no undub* / *I have an undub image* (any generation the patcher made; the first one's
   alignment defect is repaired by the PC game when it reads the files) / *make it from my discs* (PS2 disc 2
   ISO, optional Japanese release ISO for mv3320's sound; checked at once: the ROFS volumes, the files read, the
   Japanese disc's ID and file).
5. **Wii common key** — what it is, why it is needed and that the installer cannot supply it; paste it (hidden
   field) or choose a key file (or use the `common-key.txt` next to the installer when there is one). Checked at
   once against the fingerprint; then every Wii image of the run is identified in full (decrypted, `main.dol`
   hash, version). Skipped when no Wii image is read (adding the undub from the PS2 discs).
6. **Destination and options** — the folder (default `~/Games/SakuraWarsV`, `%LOCALAPPDATA%\SakuraWarsV`) with
   the space it needs and has; a start-menu entry (`.desktop` file on Linux, a shortcut on Windows); which
   version the game starts with when both are installed.
7. **Summary** — what will be done, the time it takes, and the same as a command line (without the key).
8. **Install** — the phases with a progress bar, the current item, time left; Cancel (asks first; leaves a state
   that the next run continues from); the log, copyable; on failure what went wrong and what to do next, and
   Back to try again.
9. **Done** — Start the game, Open the folder, where saves and settings live (the saves in the `save` sub-folder
   of the per-user folder `%APPDATA%\SakuraWarsV` / `~/.local/share/SakuraWarsV`, the bindings and shader caches
   in the same folder, the settings file in the installation), the controls in a few lines, the documents in the
   folder.

`--selftest SCRIPT` runs a Python script against the open window (on the window's thread, one step at a time)
so that a test can click through every page and take screenshots without touching a desktop.

### User guide (the window)

Linux: make `SakuraWarsV-setup-VERSION-x86_64.AppImage` executable and start it without arguments (or with
`--gui`). Windows: double-click `SakuraWarsV-setup-VERSION-windows-x64.exe` (SmartScreen: see "Windows:
SmartScreen" below). Then:

- **New installation**: Next on Checks; Task "New installation"; choose the `.wbfs` / `.iso` / `.ciso` of the US
  disc; on the Undub page "No undub", "I have an undub image" (choose it) or "Make it from my discs" (PS2 disc 2
  ISO, optionally the Japanese release ISO); paste the Wii common key (or choose a key file); choose the folder,
  the start-menu entry and the version to start with; Install. Every page checks what it was given when Next
  is pressed and says what is wrong in red, with what to do.
- **The undub later**: run the window again, Task "Add the other version to an installation", choose the
  installation's folder (the page shows what it has); the Undub page offers the image or the discs. From the
  discs no Wii image and no key is needed. An undub installation is offered the US release instead.
- **Remove the undub**: Task "Remove the second version". **After a new installer release**: Task "Repair or
  update" with the disc image of the installation's version (data that is complete is kept; the game is built
  again). **Uninstall**: Task "Uninstall" explains, and deletes the folder and the start-menu entry on request;
  saves are kept.
- **Stopping**: Cancel during the installation asks, then stops at the next safe point; Back and Install again
  continue from there. A failure shows the engine's message and what to do; "Copy the log" copies the whole log
  (it is also `install.log` in the folder).
- **Linux, which Python**: the window (`install-gui` inside the AppImage) uses this computer's Python 3.8+ with tkinter when it has one (its Tk
  draws with the desktop's fonts) and the bundled one otherwise (`SWV_GUI_PYTHON=bundled` forces it: its Tk
  has only the X server's core fonts, so the window is drawn in a plain fixed font). The undub builder always
  runs with the bundled Python.

### The AppImage (Linux)

Decision after the first version of this section: the Linux download is an AppImage, as the Sakura
Wars 1 port's (`packaging/build_appimage.py` there). `package.py linux` makes
`dist/SakuraWarsV-setup-VERSION-x86_64.AppImage` (session 20: named with the release; before,
`SakuraWarsV-installer-x86_64.AppImage`): the name says the architecture of the file itself, a 64-bit
x86 program (the engine, the bundled Python, the runtime); the game it builds is 32-bit (i686).

- **Tools**, as SW1 pins them, given to `package.py` (it downloads nothing) and checked by SHA-256:
  appimagetool 1.9.1 (`--appimagetool`), the type2 runtime 20251108 (`--appimage-runtime`) and its licence
  (`--appimage-runtime-licence`, shipped as `licences/LICENSE-AppImage-runtime.txt`). appimagetool runs with
  `--appimage-extract-and-run` and its temporary copy in the work folder; zstd level 19.
- **AppDir**: `AppRun`, `sakura-wars-v-installer.desktop`, the icon `sakura-wars-v-installer.png` (drawn by
  `package.py`: a white V and five pink petals on blue; nothing of the game's) and `.DirIcon`, and the staged
  tree under `opt/swv-installer` (`swv-install`, `install-gui`, `gui/`, `python/`, `payload/`, `licences/`,
  `README.txt`).
- **AppRun**: no arguments and a display: the window (`install-gui`: the system's Python with tkinter, else the
  bundled one); `--gui [ARGS]`: the window with arguments (`--selftest`); anything else: `swv-install ARGS`,
  the command line (`--help`, `--disc ... --dest ...`, `--status DIR`, ...); no arguments and no display:
  `swv-install`'s own questions. It sets `SWV_KEY_DIR` to the AppImage's folder, so that a `common-key.txt` /
  `common-key.bin` next to the AppImage file is found (nothing can be put next to the program in the
  read-only mount). Relative paths are taken from where the AppImage was started.
- **Without FUSE** the runtime says so and names `--appimage-extract-and-run`; with it (or
  `APPIMAGE_EXTRACT_AND_RUN=1`) the contents are unpacked to `$TMPDIR/appimage_extracted_<hash>` (130 MB) and
  run from there. This runtime leaves that folder in place (it is reused by the next start); it can be deleted.
- **Nothing installed refers to the AppImage**: the game is linked into DEST from the payload's objects, the
  runtime files and documents are copied, `sakurawars5.ini` names DEST's own folders, the `.desktop` entry
  names DEST's program. (Checked: no `.mount_` path in the installation; the game started after the AppImage
  had exited.)
- **Checks**: content, key and path checks run on the staged tree, on the AppDir (the icon is the one allowed
  `.png`), and on the result unpacked with `--appimage-extract`; the key scan also on the file itself; then the
  file's `--help` must start the installer.
- `dist/SHA256SUMS` lists the SHA-256 of every artifact in `dist/` (written by each `package.py` run).

### The Windows package: one program (session 20)

Request: "make it so the Windows package is a plain exe instead of the zip, like the Sakura Wars 1 PC port".
`package.py windows` makes `dist/SakuraWarsV-setup-VERSION-windows-x64.exe` (about 100 MB): a 64-bit installer in
the sense that matters to the player (its Python and its compiler are 64-bit programs; the launcher itself is a
32-bit x86 program, which every 64-bit Windows runs) that builds the 32-bit game.

| Mechanism | Verdict |
|---|---|
| PyInstaller one-file (SW1) | needs Windows to build (we cross-build on Linux); its bootloader is a common antivirus false-positive pattern; it would unpack Python on every start |
| 7-Zip / NSIS / Inno Setup self-extractors | another tool and format to pin and license; NSIS/Inno can be cross-built but are full installer languages for what is "unpack a folder once" |
| **own launcher + appended package** | **chosen**: `installer/win/setup_launcher.c` (~550 lines, built with the same clang-cl / lld-link as `swv-install.exe`) followed by the staged folder: every file compressed on its own (raw deflate, zlib level 9; stored when that is not smaller), an index (path, offset, sizes, SHA-256 per file) and a 128-byte trailer (magic `SWVSFX01`, offsets, sizes, the index's SHA-256). Decompression: `installer/win/inflate.h`, our own RFC 1951 decoder (puff-style; tested against zlib on Linux by `installer/tests/selftest.py`) |

Behaviour:

- **Cache**: the folder is unpacked once into `%LOCALAPPDATA%\SakuraWarsV-installer\<build id>` (the build id: the
  first 16 hex digits of the index's SHA-256, so it names the content), every file checked against its SHA-256, into
  `<id>.tmp-<pid>` first and then renamed, with `.complete` written last. A later start checks that every file is
  there with its size (3,100 stats) and unpacks again only what is missing. After a successful unpack, other builds'
  folders are deleted. Not enough space: a message with the MB needed and free, before anything is written.
  `--setup-info` prints the cache folder, `--setup-clean` deletes it, `--setup-extract DIR` unpacks the whole folder
  (README, licences, the old zip's contents) somewhere else.
- **Starting**: no arguments: the window (`python\pythonw.exe -I gui\swv_install_gui.py`); `--gui ARGS`: the window
  with arguments; anything else: `swv-install.exe` with the arguments exactly as given (the command line after the
  program's own name is passed on verbatim), waited for, its exit code returned. `SWV_KEY_DIR` (the exe's folder:
  `common-key.txt` / `.bin` there are found) and `SWV_INSTALLER_PROG` (its name, for the command line the window
  shows) are set for both.
- **Console**: it is a console program, so the command line behaves normally (cmd and PowerShell wait for it, output
  appears where it was started, exit codes work). Started by a double-click it has a console of its own: that window
  is hidden at once when the cache is ready, and shown with a progress line only while the first start unpacks
  (about 270 MB: a few seconds). Double-clicked with arguments (a file dropped on it) it waits for Enter at the end.
- **Two at once**: both unpack into their own `.tmp-<pid>` folder; one rename wins, the other deletes its copy and
  uses the winner's. A folder without `.complete` (a clean-up that was cut short) is replaced.
- **Paths**: all file APIs are the wide (UTF-16) ones with `\\?\` long paths, so a non-ASCII user name in
  `%LOCALAPPDATA%` and long paths work; the exe itself is only read, so it can sit on a read-only medium.
- **The installation folder** (session 25): any characters; at most 150 characters long (`swv-install` refuses a
  longer one: compilers and the game are started with it as their working directory, which Windows limits to
  MAX_PATH even where the file calls use `\\?\` paths). The installer and the game read and write every path as
  UTF-8 with the wide functions (`docs/windows_build.md`, "File names"); `sakurawars5.ini`, `swv-overlay.txt`,
  `installed.txt` and `install.log` are UTF-8.
- **Antivirus**: a program that writes programs into `%LOCALAPPDATA%` and starts them is a pattern some heuristics
  dislike. In its favour: no packer or obfuscation (the files are plain deflate, the launcher is small and readable),
  no network, nothing in the registry. Not testable here (Wine).
- **Checks**: `package.py` unpacks the finished exe with a Python implementation of the same format
  (`unpack_sfx`), compares the file list with the staged folder and runs the content, key and path checks on what
  came out; the key scan and the home-path scan also run on the exe file itself.
- `package.py windows` also makes the folder as `SakuraWarsV-setup-VERSION-windows-x64.zip` (with the
  `SakuraWarsV-setup.cmd` starter that opens the window; `--no-zip` leaves it out). It is a release file since
  the version after 1.0.1: see "Windows: virus scanners" below. Written with Python's `zipfile` (fixed dates).

Tested (session 20, Wine 11.22, private prefix; docs/bringup.md "Session 20 — release"): first start unpacks in
about 9 s, cached starts in 0.2 s; GUI tour, US installation (game objects bit-identical), the undub from the discs;
cache repair after deleting 15 files; two instances at once; `--setup-clean`; the program in a folder with spaces
and non-ASCII letters, with a `common-key.txt` beside it. [Later: the setup program has run on one real Windows
PC, which installed the game.]

### Windows: SmartScreen

The setup program is not code-signed (signing needs a paid certificate tied to a verified identity). Windows
SmartScreen may therefore show "Windows protected your PC" when it is started after a download for the first time:
"More info", then "Run anyway". It is the one program to allow: what it unpacks carries no download mark. The
command line is the same program with arguments (`SakuraWarsV-setup-VERSION-windows-x64.exe --help`). There is no
`install.ps1` (it could not be tested here: Wine has no PowerShell). Whether a download is the real one: its SHA-256
against the `SHA256SUMS` published with the release (`Get-FileHash` in PowerShell). SmartScreen's behaviour has not been
documented from a real Windows machine (Wine has none); the note above is what Windows does with unsigned downloads.

### Windows: virus scanners

VirusTotal on the 1.0.1 setup program: 4 of 67 engines flagged it, all with labels that name no malware family
(Arctic Wolf "Unsafe", Bkav Pro "W32.Malware.<hash>", SecureAge "Malicious", VBA32 "BScope.Trojan.Win32.Generic":
machine-learning and heuristic verdicts); Microsoft, Kaspersky, ESET, BitDefender and the rest found nothing. What
such engines react to is the program's shape: unsigned, new, no version information or icon, a large packed
overlay that it unpacks and starts, and a compiler inside. Done about it (not signing, which needs a paid
certificate tied to an identity):

- Every Windows program the package makes (`SakuraWarsV-setup-VERSION-windows-x64.exe`, `swv-install.exe`,
  `sakurawars5.exe`) carries version information (product, description, version, file name),
  an icon (`installer/win/app.ico`, an own drawing made by `installer/win/make_icon.py`) and an application
  manifest (`asInvoker`: it never asks for elevation), from `win_resource()` in `package.py` (`llvm-rc`, then
  linked with `/manifest:no`).
- The `.zip` is published next to the setup program, for whoever (or whichever scanner) objects to a program that
  unpacks itself.

- The folder's starter is a batch file, `SakuraWarsV-setup.cmd`, not a program. The first attempt kept the old
  120 kB launcher `SakuraWarsV-setup.exe` (find `python\pythonw.exe`, start it): VirusTotal 13 of 68, among them
  the BitDefender engine and its licensees ("Gen:Trojan.Heur3.LPT"), ESET ("Kryptik") and Malwarebytes
  ("MachineLearning/Anomalous"). A tiny unsigned program that does nothing but start another one, most of its
  bytes an icon, is the textbook shape of a dropper stub. `installer/win/gui_launcher.c` is gone.

Whether this changes any engine's verdict is not known until a release built this way is scanned. False-positive
reports to the vendors are the owner's to send.

### Results (session 18, 2026-11-28)

**Artifacts** (`installer/package.py linux|windows`, into `dist/`; payload taken with `--reuse-payload` from the
staged trees of the session-12 release build, port `ff29912`, because the port's platform sources were being
changed by another session at the time; the installer programs, the GUI, its Python and the undub builder
are new):

| Artifact | Size | Unpacked | New in it |
|---|---|---|---|
| `SakuraWarsV-installer-linux-i686.tar.xz` | 22.0 MB | 100.0 MB, 2,050 files | `install-gui`, `gui/` (2 files), `python/` (CPython 3.12.16 + Tcl/Tk 9.0.4, python-build-standalone 20261110, pruned: 51.9 MB, 717 files), `payload/undub/` (`swv_undub.py`; the undub patcher's `lib/` (5 modules), `recipe.json`, 383 patches, `VERSION.txt` naming commit `b91202bb`), 22 more licence files |
| `SakuraWarsV-installer-windows-x86.zip` | 96.4 MB | 268.1 MB, 3,101 files | `SakuraWarsV-setup.exe` (launcher, 90 kB), `gui/`, `python/` (CPython 3.12.16 + Tk 8.6, 40.7 MB, 1,739 files, with `vcruntime140*.dll`), `payload/undub/`, 13 more licence files |

`package.py` passed for both with everything new inside: no game data, art, dol-derived file or game object
code (13 / 29 binaries checked); the Wii common key in none of the 2,050 / 3,101 staged files nor in the
archives; no home directory or user name in any file (the Python trees and the vendored patcher included;
`__pycache__` is removed after the staged Python's self-check).

**Undub from the discs = undub from the image, file for file** (`swv_undub.py` output against the overlay that
the engine made from `SakuraWarsV_Undub.iso`, SHA-1 `e84946a9…`; lists and SHA-1 of every file):

| Made from | Files | Result |
|---|---|---|
| US Wii + PS2 disc 2 + Japanese release (GUI, new installation) | 325, 4.03 GB | identical to the image's overlay (325 files) |
| the same, under Wine with the Windows package (GUI, added to an installation) | 325 | identical |
| US Wii + PS2 disc 2 (command line, the three-disc overlay made again without `--jpn-disc`) | 324 | identical to the image's overlay without `mv3320.sfd`, which was removed from the folder |
| US Wii + PS2 disc 2 (GUI, after "Remove the second version"; and again from the final artifact, cancelled once during the undub phase and resumed) | 324 | identical to the image's overlay without `mv3320.sfd` |

The image's overlay against a base the engine extracted has no `.lnk` file (the one Shift-JIS name is spelled
the same on both images), so both sources give the same list. 517 recipe steps (518 with the Japanese
release) make 325 files that differ from the US release and 192 that equal it. Times on the development
machine: 13-15 s for the whole undub with 4 worker processes (discs in the page cache), 29 s under Wine.

**Tests** (own headless weston + Xwayland displays, the GUI driven by `--selftest` scripts kept in the
scratchpad, screenshots of every page there; the key read from a file outside the repositories into the test
driver's memory and typed into the masked field). Most runs used a first build of the artifacts whose GUI files
were then replaced in the unpacked folder as they were fixed; the final artifacts were run again with the
Checks page without clang, the failure tour (Linux and Wine), (iii) without the Japanese release with a cancel
in the undub phase, and uninstall:

| Test | Linux (packaged artifact) | Windows package under Wine 11.22 (private prefix) |
|---|---|---|
| Checks page | OK, also with clang missing from `PATH` (red row, the engine's message and package hint copyable) | OK (bundled compiler, 64-bit Windows) |
| (i) new installation, US only | 22 s, cancelled once during extraction and resumed; test run passed | 42 s through the GUI; game objects bit-identical to the reference; test run passed; start-menu `.lnk` made and starts the game |
| (ii) add the undub from the image | 8 s, no rebuild (`installed.txt`), `game_version=undub` | not run |
| (iii) new installation with the undub from the discs | 40 s (with the Japanese release), `.desktop` entry made | undub from the discs added to (i): 36 s, identical overlay, the game reports "Game version: Undub" |
| remove / repair / uninstall | remove 1 s; repair 18 s (data kept, rebuilt, test run); uninstall removed folder and `.desktop` | not run |
| undub first, then the US release added | undub image alone (25 s, `data_version=undub`), then "Add the other version" with the US image (8 s, 325 files in `data/us-files`); the game starts with "US Wii release (data root: Undub)" | not run |
| (iv) failures | not an image, `.rvz`, a PS2 ISO as the Wii disc (says what it is), PS2 disc 1 for the undub, a Wii image as the Japanese disc, wrong key, malformed key, a file that is not a key file, a folder that is not an installation, not enough space (window: blocked on the Destination page; engine: `no-space` before anything is written), cancel in the extraction and in the undub phase then resume | the same tour, same messages |
| (v) the game | `--game-version undub` from the installation made from the discs: "game version: Undub", subtitles on; mv1000's first subtitled line drawn (frame 11205 of an `--autostart 600` run) | `--null` run of the Wine installation: "game version: Undub", subtitle text found |

Not run: a real Windows PC (dialogs, `pythonw` and the hidden engine console, a real `.lnk` in Explorer, SmartScreen
and antivirus with an unsigned launcher); another Linux distribution, and the bundled Python on a desktop
without the system's Tk; RVZ conversion itself; a disk that fills up during writing (only the up-front space
check was provoked); `.ciso`.

## Results (2026-11-26)

Artifacts (`dist/`, gitignored), built by `installer/package.py` from `build-g` (Linux) and the Windows build
directory of `docs/windows_build.md`:

| Artifact | Size | Unpacked | Contents |
|---|---|---|---|
| `SakuraWarsV-installer-linux-i686.tar.xz` | 7.2 MB | 42 MB | `swv-install` (static x86-64 ELF, 1.0 MB); `payload/platform/swv_main.o` + `swv_platform.o` (26.9 MB); `payload/src` (865 files, 14.2 MB: 523 decomp sources 10.7 MB, 228 decomp headers 1.2 MB, 109 generated 3.9 MB, 5 compat); lists (`manifest.txt`, `tus.txt`, `assets.txt`, `cflags_*.rsp`, `link.rsp`, `preflight.*`); docs; 15 licence files |
| `SakuraWarsV-installer-windows-x86.zip` | 81.4 MB | 225 MB | `swv-install.exe` (i686, static CRT, 0.2 MB); `payload/runtime/sakurawars5.exe` (7.9 MB) + `webgpu_dawn.dll` (12.6 MB); `payload/toolchain` (`clang.exe` 113 MB, `lld-link.exe` 76 MB, 25 builtin headers; LLVM 23.1.5 official release); `payload/win` (`sakurawars5.lib`, `swvgame.def`, `game_stub.obj`, `swv_host_imports.h`); the same `payload/src`, lists, docs; 21 licence files |

Neither contains game data, game art, a dol-derived file or compiled game code. `package.py` enforces it:
file types (the list of `tools/package_common.sh` plus `.inc`, `.bin`, `.dat`, ...), no shipped object or
archive may define a symbol that the game's TUs define (checked with `llvm-nm` against the reference build's
about 18,900 symbols), and linked images are searched for the game's own log strings.

End to end, each from the unpacked release archive into an empty folder, from the retail `.wbfs`:

| | Linux | Windows installer under Wine 11.22 |
|---|---|---|
| total | **40 s** | **117 s** |
| identify + checks | < 1 s | < 1 s |
| extract 3,384 files, 6.24 GB | 11 s (image in the page cache) | 30 s |
| compile 634 TUs (16 threads) | 12 s (system clang 23.1.5) | 64 s (bundled `clang.exe`) |
| link | 1 s | 2 s (bundled `lld-link.exe`, no CRT/SDK library) |
| test run `--null --frames 600` | 16 s | 20 s |
| result | `sakurawars5` 24.4 MB | `swvgame.dll` 2.6 MB (imports: `sakurawars5.exe` only) next to the shipped exe + `webgpu_dawn.dll` |

- The Linux extraction is byte-identical to the existing `dtk`/Dolphin extraction (`diff -r`), except that the
  one Shift-JIS named file of the disc (a stray Windows shortcut) is stored with `_` for the non-ASCII bytes;
  empty directories of the file table are created. The 9 generated asset includes are byte-identical to dtk's.
- Windows: the game objects built by the bundled compiler under Wine are bit-identical to the reference
  (SHA-256 `831059d0...`), also when installing into a path with a space.
- Game run, `--autostart 600 --autobattle --sequence 2001 --frames 6000`, screenshot every 300 frames, the
  Linux-installed build, the Wine-installed Windows build (Vulkan through winevulkan) and `build-g` side by
  side: all three exit 0 and go through the same scenes (strap screen, logos, title, New Game, Liberty Island
  intro, story scenes with portraits, into the battle tutorial with HUD); frames 300-1200 are pixel-identical
  (`compare -metric RMSE` = 0) in all three, later frames differ by text-typing/animation phase (the three runs
  were not frame-locked). The Windows autoplay working also shows that the function-pointer comparisons across
  the exe/DLL boundary see real addresses.
- Other paths exercised: re-run on a finished installation (27 s, nothing extracted again), `--data DIR`,
  `--check-disc`, a non-image file, a missing image, a missing compiler (`--cc`), the undub image.
- The undub image: accepted with the note described above; same game objects as from the retail image. At
  the time of these measurements the installed game segfaulted at the start of the first battle in
  `SlgArmsSystem_CreateResourceInGarden` after `[Error][SLG][Garden] Fail _solveArmsR()` / `_solveArmsN()`.
  Resolved in session 10 (undub): defective data on the image, repaired by the port at read time (section 3,
  "The undub image"). The artifacts in `dist/` predate that and have to be rebuilt with `package.py`.

Developer paths in what ships (state of 2026-11-26; resolved in session 12 below): our own TUs are recompiled
with `-ffile-prefix-map` and without debug info, the default data root is empty, the installer is built the same
way. The `#line` directives of the sources generated by `tools/pc_xform.py` name the staged copy
(`src/decomp/...`), not the packaging machine's path. What remained at that time were source file names inside
prebuilt third-party code: 267 strings in `swv_platform.o` (265 Dawn/abseil `__FILE__`s under
`.../build-g/_deps/dawn-src`, 2 generated Dawn files), 304 in `webgpu_dawn.dll`, 3 in `sakurawars5.exe` (abseil
headers).

### Session 11: the common key is asked from the user (2026-11-27)

Both artifacts were rebuilt without the key (sizes unchanged: 7.3 MB and 81.4 MB) and tested from the unpacked
archives; the tables above are the measurements of 2026-11-26 and still describe the rest.

- Linux, retail `.wbfs` and the undub `.iso`, `--check-disc`: accepted with the key from `--common-key` (plain
  hex and `0x..,` list), `--common-key-file` (16-byte file, hex text file), `WII_COMMON_KEY`, `common-key.bin`
  and `common-key.txt` next to the program, and typed at the prompt (pseudo-terminal; nothing typed is echoed).
  A key with one wrong digit from the option, the environment and a file, a file that is not a key file, a
  missing file, and no key without a terminal each end with exit code 1 and their own message before anything
  is read or written (no destination folder is created). No output and no `install.log` contained the key.
- Linux end to end: retail `.wbfs`, key from the environment, into an empty folder, 26 s, test run passed
  (headless display); the undub `.iso` with `--data` and `--common-key-file`, 17 s, test run passed.
- Windows installer under Wine 11.22 (fresh prefix, headless display): the same sources and failures with
  `--check-disc`; end to end from the retail `.wbfs`, game objects bit-identical to the reference
  (SHA-256 `677f32ea...`), test run passed. In the first run one of 634 compiler processes ended with exit
  code 1 and no output (a fresh Wine prefix starting 16 `clang.exe` at once); the re-run compiled the rest,
  and a later `--force` run did everything in one go (38 s). The prompt was driven through a pseudo-terminal
  (Wine's console): input hidden, wrong input rejected, key accepted.
- `keyscan.py tree`: 0 hits in the working tree. `package.py`: 0 hits in the 904 / 944 staged files and in both
  archives. `keyscan.py history` finds the key in the commits that contain the earlier `installer/src/disc.c`;
  that history has to be rewritten before the repository is first pushed.
- The Windows build directory has to be current before `package.py windows` (it takes the member lists of the
  port's own libraries from it): after a source file is added, `cmake .` and
  `ninja swv_gfx swv_snd swv_cri swv_rvl swv_rvl_mem swv_rvl_layout` there.

### Not done / not verified

- **Real Windows** (as of session 12; since then the installer has run on one real Windows PC): everything
  Windows was run under Wine. Not verified: the installer's file and folder
  dialogs (double-click path), the key prompt in a real console window (hidden input, pasting), console behaviour when double-clicked, non-ASCII and long paths, antivirus
  reaction to a program that unpacks a compiler and builds a DLL, the exe/DLL circular import with the real
  loader, and everything `docs/windows_build.md` lists for the game itself.
- **Other Linux distributions**: built and tested on the Arch development machine only. What the shipped
  objects need from the user's glibc was measured and reduced ("glibc / libstdc++ baseline"), but no link or run
  on another distribution has been made. The preflight failure path (missing 32-bit packages) prints the package lists but was not
  exercised on a machine that lacks them. Other clang versions than 23 were not tried.
- Disk-full and unreadable-image paths have code and messages but were not provoked. `.ciso` and split
  `.wbfs`/`.wbf1` are implemented from the format descriptions and untested (no such file at hand); the ISO
  path was tested with the undub image, WBFS with the retail dump.
- No cluster hash (H0-H3) verification of the image: a damaged dump is only caught by the dol SHA-1, by file
  sizes, or later by the game. `nod` would give that and RVZ/WIA.
- The licence collection is automatic (top-level licence files of the fetched dependencies and Dawn's main
  third-party parts, the port's own `LICENSE` (CC0 1.0), the decomp's `LICENSE`, and the notices of the two
  vendored headers, pl_mpeg and stb_image_write, cut from the headers themselves). A release needs a manual
  pass for completeness (e.g. the remaining Dawn third_party directories; on Linux the libraries taken from the
  system are not shipped and have no licence file in the archive).
### Session 12: release builds, path-neutral artifacts, glibc baseline (2026-11-27)

#### Release builds

```sh
tools/build_release.sh linux      [--deps-from build-g]              # -> build-release-linux/
tools/build_release.sh windows    [--deps-from /path/to/build-win32] # -> build-release-windows/
```

One command per platform; both directories are gitignored (`/build*/`). The script configures with `Release`,
`-DSWV_DEFAULT_DATA_ROOT=` (empty) and `-DSWV_RELEASE_BUILD=ON`, builds `sakurawars5`, and then searches the
program, `webgpu_dawn.dll` and the contents of every static library for the home directory and the user name of
whoever ran it; a hit is an error. Windows is the clang-cl cross build against the xwin splat
(`docs/windows_build.md`).

`SWV_RELEASE_BUILD` includes `cmake/release.cmake` before aurora is added, so its directory-level options reach
every target of the tree, the fetched dependencies included:

| Setting | Why |
|---|---|
| `-ffile-prefix-map=` (clang-cl: `/clang:-ffile-prefix-map=`) for C and C++: checkout -> `.`, a build directory outside it -> `build`, decomp -> `decomp`, xwin splat -> `xwin`, home directory -> `home` | `__FILE__`, `__builtin_FILE()` and `std::source_location` no longer hold absolute paths. Dawn, abseil and SDL put `__FILE__` into their diagnostics; that was the whole leak. A source of Dawn now reads `./build-release-linux/_deps/dawn-src/...` (Windows: `build-release-windows\_deps\dawn-src\...`) |
| `/Brepro` for compiles and links (Windows) | no time stamps in COFF objects and PE headers |
| `SOURCE_DATE_EPOCH` = time of the last commit (set by the script) | `__DATE__` / `__TIME__` do not depend on when the build ran |
| `-O2 -DNDEBUG` as the Release flags on Linux | CMake's Release default is `-O3`; every run of the game so far used `-O2` (`build-g` is RelWithDebInfo), and `package.py` hands these flags to the user's compile of the game. clang-cl's Release is `/O2` already |
| build type Release | no debug information, so no `DW_AT_comp_dir` and no PDB (nothing for `/pathmap` or `/pdbaltpath` to do) |

Nothing else in Dawn's CMake embeds a path: no generated header and no `DAWN_*` definition holds one (checked
with `strings` on the results, table below).

`--deps-from BUILD_DIR` copies the fetched and patched dependency sources (`_deps/*-src`) of another build
directory and configures with `FETCHCONTENT_FULLY_DISCONNECTED=ON`: nothing is downloaded, and the sources sit
where a fresh build has them. Both release builds of this session were made that way (Linux from `build-g`,
Windows from the earlier Windows build directory); **no network fetch was needed**, and a build with a fresh
download was therefore not exercised in this session.

`package.py` drops the path maps from the game's compile flags it ships (`cflags_*.rsp`): the user's compile
runs on relative paths inside the payload.

Strings that contain the builder's home directory (`strings -a FILE | grep -c`):

| Shipped file | before (2026-11-26 artifacts) | release build |
|---|---|---|
| `payload/platform/swv_platform.o` (Linux) | 267 | 0 |
| `payload/platform/swv_main.o` | 0 | 0 |
| `payload/runtime/webgpu_dawn.dll` | 304 | 0 |
| `payload/runtime/sakurawars5.exe` | 3 | 0 |
| `swv-install`, `swv-install.exe` | 0 | 0 |
| the game linked at install time (`sakurawars5`, `swvgame.dll`) | not measured | 0 |

`package.py`'s check covers every file of the staged tree (914 files Linux, 952 Windows), not only these, and
stops the packaging on a hit. It was seen to fire: on the old staged trees (the 267 / 304 / 3 strings), and on
the first packaging from a release build, where the path maps themselves had got into `cflags_c.rsp`.

Not claimed: bit-for-bit identical artifacts from two different machines. The settings above remove the known
sources of difference (paths, time stamps), but two independent builds were not compared; the Linux platform
object also contains the release machine's libstdc++.

#### glibc / libstdc++ baseline (Linux)

The Linux platform part is a relocatable object that the user's linker binds against the user's libraries. So
what matters is not the symbol versions a link on the release machine produces (`GLIBC_2.44` here: newer
versions of old functions such as `fstat`, `acosf`) but whether every symbol **name** the objects need exists in
the user's library. Measured as the version in which each needed name first appeared (lowest version node in
this machine's 32-bit `libc.so.6` / `libm.so.6` / `libstdc++.so.6`), Arch, glibc 2.44, GCC 16.2:

| | newest glibc symbols needed | newest libstdc++ symbols needed |
|---|---|---|
| artifact of 2026-11-26 (objects from `build-g`) | **2.38**: `__isoc23_strtol`, `__isoc23_strtoul`, `__isoc23_strtoll`, `__isoc23_strtoull`, `__isoc23_sscanf` | **GLIBCXX_3.4.35** (GCC 16): `std::__detail::__wait_impl` & co.; also 3.4.32, 3.4.30, 3.4.29; CXXABI_1.3.11 |
| now, shipped objects | **2.33**: `fstat`, `stat`, `lstat64`, ... (before 2.33 these are in `libc_nonshared.a`, which every link uses); then 2.32 `__libc_single_threaded`, 2.30 `pthread_cond_clockwait` | **none** (no libstdc++ dependency) |
| now, the game as linked here (`objdump -T`) | binds up to `GLIBC_2.44` on this machine (by name: 2.33, as above); `GCC_4.2.0` from `libgcc_s.so.1` | no `libstdc++.so.6` in `NEEDED` |

What the old numbers excluded: libstdc++ from GCC 16 exists only in rolling distributions and Fedora 44; not in
Ubuntu 24.04 / 25.10, Debian 13, Fedora 43 or anything older. glibc 2.38 excludes Debian 12 (2.36), Ubuntu
22.04 (2.35), RHEL / Alma / Rocky 9 (2.34), openSUSE Leap 15.5.

What was done (all in `installer/package.py`, no install needed):

- **Static libstdc++ in the platform object.** The members of the release machine's 32-bit `libstdc++.a` that
  the platform part needs are linked into `swv_platform.o` (+3.3 MB; `--shared-libstdcxx` switches back to the
  user's `libstdc++.so.6`). The user's link then names no C++ library; `package.py` fails if a symbol the
  shared libstdc++ would have provided is left undefined. The game's own C++ uses no library. libstdc++ is
  GPL-3.0 with the GCC Runtime Library Exception; the exception text is put into `licences/`.
- **`installer/linux/glibc_compat.c`**, linked into the same object: hidden definitions of the `__isoc23_*`
  names (glibc 2.38's C23 redirects of `strtol` and `sscanf`, on top of the classic functions) and of
  `arc4random` (2.36; needed by the static libstdc++'s `std::random_device`; on `getentropy`, 2.25). Hidden:
  they are not exported to the process's shared libraries.
- **An enforced baseline**: `package.py` computes the table above for the objects it ships and fails above
  `GLIBC_BASELINE` (2.34). A newer redirect in a future glibc header shows up there instead of at a user.

By the symbols, the Linux installer's platform part now links against **glibc 2.34 or newer** (RHEL 9, Ubuntu
22.04, Debian 12 and later). This is a statement about symbol names, **not a tested result**: no older
distribution, container or chroot is installed here, so nothing was linked or run against an older glibc. Known
gaps that such a test would close:

- data-symbol sizes and struct layouts taken from the newer headers (none known to have changed in the range);
- the `libgcc` of an older GCC (the objects need `__divmoddi4`, GCC 7, from the user's `libgcc.a`);
- **SDL 3, the practical limit**: the game links the distribution's 32-bit `libSDL3.so.0` and was built
  against SDL 3.4.20 headers. Debian 12 and Ubuntu 22.04 / 24.04 have no SDL 3 package at all, and a
  distribution with an older SDL 3 than the release machine's may lack functions the platform part uses (SDL's
  symbols carry no versions, so this cannot be measured here). Linking SDL 3 statically into the platform
  object, as on Windows, would remove it; not done (SDL's Linux backends want the X11 / Wayland / audio
  development files at build time, and a static SDL loads them at run time);
- the user's clang must compile the 635 game TUs: only clang 23 was tried.

The options for a real guarantee, for the project to choose: build the platform part in a container or chroot of
the oldest distribution to be supported (the standard answer; needs podman / docker or a chroot, not installed
here, and that distribution needs a clang new enough for Dawn's C++20); or state the requirement as it is
tested ("built on Arch, 2026-11; other distributions untested") in the release notes; or ship only for
distributions that have SDL 3 packages, where the glibc is 2.39 or newer anyway.

#### Artifacts and tests of this session

Both artifacts were rebuilt from the release builds (port `692afaf` + working tree, decomp `8b14005`):

| Artifact | Size | Unpacked | Files | Changes against the tables above |
|---|---|---|---|---|
| `SakuraWarsV-installer-linux-i686.tar.xz` | 7.8 MB | 45.6 MB | 914 | `swv_platform.o` 30.0 MB (static libstdc++), `swv_main.o` 0.15 MB; 16 licence files (+ libstdc++); link line without `-l:libstdc++.so.6` |
| `SakuraWarsV-installer-windows-x86.zip` | 81.4 MB | 224.9 MB | 952 | `sakurawars5.exe` 7.9 MB, `webgpu_dawn.dll` 12.6 MB; otherwise as before |

`package.py` passed for both: no game data, art, dol-derived file or game object code (3 / 7 binaries checked
by symbol); the common key in none of the staged files nor in the packed archives (`keyscan`, self test 15
forms); no home directory or user name in any file. The game's compile flags are unchanged (`-O2`; the
Windows reference objects have the same SHA-256 as in session 11, `677f32ea...`).

Tests, from the unpacked archives, with the key from a file outside the repository (`--common-key-file`),
headless display (own weston + Xwayland), dummy audio:

- **Linux**: failure paths (a file that is not an image, a missing image, a wrong key file, no key without a
  terminal, a missing compiler) each exit 1 with their message; `--check-disc` accepts the retail `.wbfs` (key
  from the file and from `WII_COMMON_KEY`) and the undub `.iso`. Full install from the retail `.wbfs` into an
  empty folder: **25 s**, test run passed; the result needs `libc`, `libm`, `libgcc_s`, SDL3, zlib, zstd,
  libpng, FreeType and no `libstdc++.so.6`.
- **Windows installer under Wine 11.22** (fresh private prefix): the same failure paths and `--check-disc`
  results. Full install from the retail `.wbfs`: in the first run one of the 634 `clang.exe` processes crashed
  right after the first start of 16 compilers in the fresh prefix, and Wine's crash handler (`winedbg --auto`)
  then waited on the headless desktop until it was killed, which ended the run with exit code 1 (the same
  one-in-634 failure as in session 11; with `WINEDLLOVERRIDES=winedbg.exe=d` it fails at once instead of
  hanging). The re-run compiled the one missing unit and finished: game objects **bit-identical** to the
  reference (`677f32ea...`), `swvgame.dll` 2.6 MB linked, test run passed.
- **Game run**, `--autostart 600 --frames 3000`, a screenshot every 300 frames: the Linux-installed game, the
  Wine-installed game (Vulkan through winevulkan) and `build-g` side by side. All three exit 0. Frames 300 to
  1200, 2100 and 2700 are pixel-identical in all three (`compare -metric RMSE` = 0); 1500, 1800 and 3000 (and
  2400 on Windows) show the same scenes (title with moving sparkles, the opening movie) in a different
  animation phase, as in the earlier three-way comparison.
- No log of these runs and neither `install.log` contains the key.

Not tested: a real Windows machine; any other Linux distribution; a release build with a fresh download of
the dependencies; `.gitlab-ci.yml` on a runner (`docs/windows_build.md`, "CI").

Housekeeping: the older packages in `dist/` (`SakuraWarsV-linux-i686*`, `SakuraWarsV-windows-x86`, made by
`tools/package_*.sh`) contained the compiled game and were deleted. Those scripts are development tools now:
they write to `dist/dev-only/`, put a `NOT-FOR-RELEASE.txt` into the folder and make no archive.

### Policy questions (state at the first release)

1. Shipping the decomp **source** in the artifact (section 1): as built (the source is shipped; the decomp is a
   public repository). Fetching it at install time or moving the plain numeric tables to dol extraction remain
   options.
2. The Wii **common key**: decided, session 11. It is not included; the installer asks the user for it
   (section 3, "The Wii common key").
3. **Modified dols**: accepted with a warning (now); refusing them remains an option. (The undub's patch is known
   and covered.)
4. Bundling the official LLVM binaries (190 MB unpacked): as built (bundled; it keeps the bit-identical check).
5. **Linux baseline** (session 12): which distributions a release promises. The platform part links by symbol
   against glibc 2.34 and newer and carries its own C++ runtime; since session 20 SDL 3 is linked statically in
   release builds. Only Arch was tested: the README states it that way.
6. **Static libstdc++** in the Linux platform object (GPL-3.0 with the GCC Runtime Library Exception, which
   permits it): keep (default), or `--shared-libstdcxx` and require the user's libstdc++ to be as new as the
   release machine's (GCC 16 today).

## How to rebuild the artifacts

```sh
# 1. the release builds (path-neutral; "Release builds" above). Need the decomp checkout with its
#    build/SAKENS/include (asset includes; read at packaging time only, never shipped) or the placeholder includes
#    of installer/placeholder_assets.py (docs/release.md); Windows also the xwin splat
tools/build_release.sh linux      # --deps-from build-g: reuse already fetched dependency sources
tools/build_release.sh windows    # --deps-from /path/to/an/earlier/windows/build

# 2. the pinned downloads (installer/pins.py: Python with Tk, LLVM for Windows, the AppImage tools, licence texts)
python3 installer/fetch_deps.py --dir DOWNLOADS

# 3. the artifacts, into dist/ (with SHA256SUMS)
python3 installer/package.py linux --downloads DOWNLOADS     # from build-release-linux
python3 installer/package.py windows --downloads DOWNLOADS   # from build-release-windows
```

`tools/ci_build.sh linux|windows` does all of this from a clean checkout, as the pipeline does (docs/release.md).
The single options below (`--llvm-win`, `--python-archive`, ...) still exist; `--downloads` supplies their
defaults.

Session 18 (the window, section 7): both commands also take `--python-archive FILE` (python-build-standalone
20261110, `cpython-3.12.16+20261110-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz` /
`...-x86_64-pc-windows-msvc-install_only_stripped.tar.gz`, SHA-256 pinned in `package.py`; package.py downloads
nothing) and `--python-licences DIR` (that release's `LICENSE.*.txt` and Tk's `license.terms`, also pinned),
`--undub-repo DIR` (default `../sakura-wars-v-wii-undub`) and `--undub-commit REV` (default `HEAD`; recorded in
`payload/undub/patcher/VERSION.txt` and `manifest.txt`). `--no-gui` makes the command-line-only artifact.
`--reuse-payload STAGED-TREE` (developer) takes `payload/` and `licences/` of an earlier staged tree and makes
only the installer programs, the GUI, the Python and the undub builder new.

`--build DIR` packages from another build directory (a developer build such as `build-g` works for trying the
installer, but the path check at the end refuses the result: its third-party objects carry build paths).
After a source file is added to the port, run the release build again before packaging: `package.py` takes
the member lists of the port's own libraries from the build directory.

Work directories: `build-inst-linux/`, `build-inst-windows/` (gitignored; they contain the reference game
objects). A Linux build of `swv-install` can install a Windows payload with cross tools for development:
`swv-install --payload .../payload --cc clang-cl --ld lld-link --no-verify ...`.
