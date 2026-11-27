# tools

Scripts and test programs of the PC port. None of them contains or produces game data that is kept in the
repository. `DECOMP` is the decompilation checkout (`../sakura-wars-so-long-my-love-sakens`, branch `pc-port`),
`BUILD_DIR` a configured build directory of the port with `compile_commands.json` (for example `build-g`).
Each script's header has the details; `docs/bringup.md` records what each one found.

## Used by the build

| Tool | What it does |
|---|---|
| `pc_xform.py IN OUT [--cxx]`, `pc_xform.py --scan OUT.cmake SRC... -I INCDIR...` | build-time copy of the game sources that a macro cannot adapt (mixed C/C++ files, `.ctors` entries); run by `cmake/game.cmake` |
| `ldscript_aliases.py DECOMP OUT.c [--lib libswv_game.a] [--version SAKENS] [--report OUT.txt]` | resolves the symbol aliases of the Wii linker script for the PC link and generates the this-adjusting thunks |
| `package_linux.sh [BUILD_DIR [OUT_DIR]]`, `package_windows.sh [BUILD_DIR [OUT_DIR]]`, `package_common.sh` | folders with a prebuilt game for testing (`dist/`). They contain compiled game code, so they are **not** release artifacts; a release is the installer (`installer/package.py`, `docs/installer.md`). `package_common.sh` also holds the README text of an installed game |

## Checks (read-only; expected result: no findings)

Run them after changes to the decompilation or to the game's compile flags.

| Tool | What it checks |
|---|---|
| `abi_check.py BUILD_DIR [--O0] [--platform] [--defs SDK_SIGS.json] [--skip RE]` | every direct call against the callee's definition, on clang IR: argument classes and order, struct returns. mwcc passed ints and floats in separate registers, so mismatched prototypes worked on the Wii and do not on x86 |
| `indirect_call_scan.py BUILD_DIR [--list]` | calls through function pointers against the functions whose address is taken (callbacks, tables, vtable slots) |
| `narrow_return_scan.py BUILD_DIR [--list]` | functions that return 8- or 16-bit values and are read as a full word by a caller |
| `localsize_scan.py DIR` | a call passes the address of a stack local that is smaller than what the callee reads or writes. `DIR` holds the LLVM IR of the game TUs (`-O1 -fno-inline -emit-llvm -S`; recipe in `docs/bringup.md`, "Resuming (commands)") |
| `bitfield_scan.py DECOMP` | bitfield declarations without a reversed `TARGET_PC` variant (mwcc allocates bitfields from the most significant bit) |
| `fcscan.py [sum\|CATEGORY]` | classifies every FourCC-looking 32-bit constant in the decompilation's `src/` (wrapped, compared, passed, stored, in a table) to find tags still compared in the wrong byte order. The path of the decompilation is fixed at the top of the script |
| `proto_mismatch.py DECOMP [--all \| --calls]` | declarations and calls with a different number of parameters than the definition |
| `layout_diff.py REF_BUILD OTHER_BUILD [--all] [--jobs N] [--filter RE]` | record layouts of every game TU compared between two builds (Linux against Windows) |
| `cxx_abi_scan.py BUILD_DIR OUT.json [--decomp DECOMP] [--filter SUBSTR] [-j N]` | inventory of the game's polymorphic C++ classes (input of `cxx_vconvert.py`) |
| `sdk_sigs.py DECOMP OUT.json [-j N]` | argument classes of the functions the decompilation's library sources define (input of `abi_check.py --defs`) |
| `unresolved_symbols.py LIBSWV_GAME_A OUT.txt [--decomp DECOMP]` | external symbols the game objects need, grouped by library; produced `docs/unresolved_symbols.txt` |
| `gfx_test/sdk_abi_check.py GAME_BUILD_DIR GFX_BUILD_DIR` | the game's calls into the graphics / input bridge against the bridge's definitions |

## Rewrite tools (they edit the decompilation, always inside `#ifdef TARGET_PC`)

They print what they would do and change files only with `--apply` (`cxx_vconvert.py`: the `apply` command,
`--dry-run` to preview). The Wii build must stay byte-identical
afterwards (the decompilation's own `ninja` checks the SHA-1 of `main.dol`).

| Tool | What it rewrites |
|---|---|
| `swap_rewrite.py [--apply] FILE...` | open-coded 32-bit byte swaps → `SWV_SWAP32(x, expr)` |
| `fourcc_rewrite.py [--apply] [--list] FILE...` | FourCC constants compared with natively loaded words → `SWV_FOURCC(...)` |
| `be_tables.py DECOMP [--apply]` with `be_tables.txt` | big-endian tables kept as `u8[]` initialisers: bytes reversed per field for the PC; the table list and field widths are in `be_tables.txt` |
| `bitfield_reverse.py FILE... [--apply]` | bitfield groups declared in reverse order for the PC |
| `cxx_vconvert.py model\|probe\|asserts\|apply\|pcprobe SCAN.json ...` (see its header) | mwcc's C++ object model (vptr position, vtable layout, one destructor slot) for classes with virtual functions |
| `gfx_test/wgpipe_rewrite.py [--apply] FILE...` | the game's direct GX FIFO stores (`*(volatile f32 *)0xCC008000 = x`) → `SWV_WGP_*` |

## Test programs

Stand-alone programs for one platform layer each, built from their own `CMakeLists.txt`. Those that read game
files take the path of an extracted disc on the command line or from the environment; none is needed to build
the game.

| Directory | Tests | Described in |
|---|---|---|
| `aurora_smoke/` | aurora + Dawn as a 32-bit program: window, a few frames (`--null --frames N`) | `docs/aurora_build.md` |
| `gfx_test/` | the GX bridge with real disc textures; also `ninja_link_libs.py` (reuses an existing aurora build) and `patch_converter.py` (the texture-converter fix as first proposed; it is in the decompilation now) | `docs/gfx_bridge.md` |
| `rvl_test/` | OS, threads, alarms, heaps, DVD, NAND | `docs/rvl_platform.md` |
| `cri_test/` | ADX, AFS and Sofdec decoding | `docs/cri.md` |
| `snd_test/` | the sound archive player and mixer | `docs/sound.md` |

## `dev_runs/`: helpers for automated runs of the game

Written during bring-up for one machine: the scripts `cd` into a fixed checkout path and expect the build in
`build-g`, so adapt the paths before using them elsewhere. Output goes to `$SWV_RUN_DIR` (default
`/tmp/swv_runs`). The game's options they pass are in `docs/controls.md`.

| File | What it does |
|---|---|
| `runheadless.sh NAME FRAMES SHOT_EVERY [args...]` | runs the game on a headless weston + Xwayland display with dummy audio, a fresh save folder and a screenshot every `SHOT_EVERY` frames. `SWV_HEADLESS_DISPLAY=:N`, `SWV_SAVE_FROM=DIR`, `SWV_DATA=DIR`. The usual way to run without the desktop |
| `runlong.sh NAME FRAMES SHOT_EVERY [args...]` | the same on the current display, fresh save folder |
| `runsave.sh NAME FRAMES SHOT_EVERY [args...]` | starts from a copy of the save folder `save_ep1` |
| `gslg3.sh NAME FRAMES GDBSCRIPT ARGSFILE [args...]` | runs battle 2001 under gdb with a script of breakpoints |
| `g10.gdb` | gdb script: logs the calls of the battle event-script instructions |
| `args40.txt`, `argsb.txt`, `argse.txt`, `argsf.txt` | frame-scheduled `--input` sequences from before `--autostart` existed (title → New Game → first scenes / first battle) |
| `runredir.sh`, `w1_run.sh`, `redirect.py` | obsolete: kept the window composite-redirected so that ImageMagick `import` could capture it. Screenshots are read back from the GPU now and need none of this |
| `dectex.py IDX [PAL1 [PAL2]] OUT.png` | decodes a dumped CI4 / CI8 texture with its palette(s) to a PNG. It expects the file names of an earlier dump format (`..._WxH_fN.idx`); `SWV_DUMP_TEX` writes `tex_*.bin` / `tlut_*.bin` now, so rename or adapt |
