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
| `build_release.sh linux\|windows [--deps-from BUILD_DIR] [--jobs N] [-- cmake args]` | the release build: configures and builds `build-release-linux/` or `build-release-windows/` with `Release`, no default data root and `SWV_RELEASE_BUILD=ON` (`cmake/release.cmake`: file prefix maps for the whole tree, `/Brepro` on Windows, `-O2` on Linux), then fails if the home directory or the user name of whoever built is in the program or in a library. `--deps-from` copies the fetched dependency sources of another build directory instead of downloading them. Input of `installer/package.py` (`docs/installer.md`, "Release builds") |
| `package_linux.sh [BUILD_DIR [OUT_DIR]]`, `package_windows.sh [BUILD_DIR [OUT_DIR]]`, `package_common.sh` | **development only**: folders with a prebuilt game for testing on your own machines (`dist/dev-only/`, each with a `NOT-FOR-RELEASE.txt`, no archive). They contain compiled game code, so they are **not** release artifacts and must not be published; a release is the installer (`installer/package.py`, `docs/installer.md`). `package_common.sh` also holds the README text of an installed game, which `package.py` uses |
| `ci_build.sh linux\|windows [--release VERSION]` | a release package from a clean checkout with no disc and no game file: fetches the pinned decomp and undub (`installer/pins.py`), writes placeholder asset includes (`installer/placeholder_assets.py`), fetches the pinned downloads, runs `build_release.sh` and `installer/package.py`. What the pipeline's `linux` / `windows` jobs run (`docs/release.md`) |
| `pso_list.py collect\|build\|check ...` | the pipeline pre-warm list `platform/gfx/pso_list.txt`: `collect` makes it from the per-user `pipeline_cache.db` files of coverage runs (`dev_runs/pso_coverage.sh`), `build` turns it into `initial_pipeline_cache.db` (run by the build and by `installer/package.py`; refuses a list made for another pipeline stamp), `check` validates it and prints what it holds. Regenerating: `docs/release.md`, "Pipeline pre-warm list"; format: `docs/gfx_bridge.md`, "Pipelines and caches" |

## Checks (read-only; expected result: no findings)

Run them after changes to the decompilation or to the game's compile flags.

| Tool | What it checks |
|---|---|
| `abi_check.py BUILD_DIR [--O0] [--platform] [--defs SDK_SIGS.json] [--skip RE]` | every direct call against the callee's definition, on clang IR: argument classes and order, struct returns. mwcc passed ints and floats in separate registers, so mismatched prototypes worked on the Wii and do not on x86 |
| `indirect_call_scan.py BUILD_DIR [--list]` | calls through function pointers against the functions whose address is taken (callbacks, tables, vtable slots) |
| `narrow_return_scan.py BUILD_DIR [--list]` | functions that return 8- or 16-bit values and are read as a full word by a caller |
| `localsize_scan.py DIR` | a call passes the address of a stack local that is smaller than what the callee reads or writes. `DIR` holds the LLVM IR of the game TUs (`-O1 -fno-inline -emit-llvm -S`; recipe in `docs/bringup.md`, "Resuming (commands)") |
| `bitfield_scan.py DECOMP` | bitfield declarations without a reversed `TARGET_PC` variant (mwcc allocates bitfields from the most significant bit) |
| `fcscan.py [sum\|CATEGORY]` | classifies every FourCC-looking 32-bit constant in the decompilation's `src/` (wrapped, compared, passed, stored, in a table) to find tags still compared in the wrong byte order. The decompilation is `$SWV_DECOMP_DIR`, else the checkout next to the port |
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

## Save tool (testing aid)

Written to reach the parts of the game that open only after it has been finished (the gallery of the Free & Easy
Day), so that the port's viewers there could be tested. It changes your own save and contains no game data.

| Tool | What it does |
|---|---|
| `save_unlock.py SAVEDIR [--show] [--marks] [--all] [--routes all\|NAME,...] [--cg] [--movies] [--bromides] [--extras] [--dry-run] [--tables-from PATH]` | edits the system part of `SAVEDIR/savefile.dat` so that the gallery of "The Free & Easy Day in N.Y." is open: endings recorded, event pictures, movies, bromides, password rewards. It sets the flags the game itself sets and leaves the save slots, the suspend data, the options and every other flag alone; prints each change; makes `savefile.dat.bak-DATE-TIME` first (copy it back to revert). `--show` lists what a save holds (also the read marks per script; `--marks` adds which messages). Works on PC saves and on Wii saves (Dolphin's NAND folder). The file's scrambling tables and the gallery's event picture lists are game data: they are read from the game program (`sakurawars5`, `swvgame.dll`), a `main.dol` or the decompilation at run time (`--tables-from`). Format and flag list: `docs/save_format.md` |

## Test programs

Stand-alone programs for one platform layer each, built from their own `CMakeLists.txt`. Those that read game
files take the path of an extracted disc on the command line or from the environment; none is needed to build
the game.

| Directory | Tests | Described in |
|---|---|---|
| `aurora_smoke/` | aurora + Dawn as a 32-bit program: window, a few frames (`--null --frames N`) | `docs/aurora_build.md` |
| `gfx_test/` | the GX bridge with real disc textures; also `ninja_link_libs.py` (reuses an existing aurora build) | `docs/gfx_bridge.md` |
| `rvl_test/` | OS, threads, alarms, heaps, DVD, NAND | `docs/rvl_platform.md` |
| `cri_test/` | ADX, AFS and Sofdec decoding | `docs/cri.md` |
| `snd_test/` | the sound archive player and mixer | `docs/sound.md` |

## `dev_runs/`: helpers for automated runs of the game

Written during bring-up. The scripts find the port checkout from their own location and can be started from
any directory. The game's options they pass are in `docs/controls.md`. Environment:

| Variable | Meaning |
|---|---|
| `SWV_BUILD_DIR` | build directory with `sakurawars5`, relative to the checkout or absolute (default `build-g`) |
| `SWV_RUN_DIR` | where logs, save folders and screenshots go (default `/tmp/swv_runs`) |
| `SWV_DATA` | the game data (the disc's `files` directory); read by the game itself. Without it the game uses `sakurawars5.ini` or the data root the build was configured with (`-DSWV_DEFAULT_DATA_ROOT`) |
| `SWV_HEADLESS_DISPLAY`, `SWV_SAVE_FROM` | `runheadless.sh` only: an existing X display `:N` to use; a save folder to start from |

Other variables the tools read: `SWV_DECOMP_DIR` (`fcscan.py`: the decompilation checkout; the CMake option of the
same name is separate), `SWV_TEST_DISC` (`rvl_test`: the disc's `files` directory; else `SWV_DATA`),
`SWV_DATA_ROOT` / `SWV_DISC_ROOT` (the other test programs, `docs/controls.md`).

| File | What it does |
|---|---|
| `runheadless.sh NAME FRAMES SHOT_EVERY [args...]` | runs the game on a headless weston + Xwayland display with dummy audio, a fresh save folder and a screenshot every `SHOT_EVERY` frames. The usual way to run without the desktop |
| `pso_coverage.sh [NAME...]` | the coverage runs for the pipeline pre-warm list (title, New Game, every battle and the ADV parts between them; autoplay and win cheat), each from empty caches in its own home / XDG folders under `$SWV_RUN_DIR/pso/NAME`, `PSO_JOBS` at a time; then `pso_list.py collect` (`docs/release.md`, "Pipeline pre-warm list") |
| `runlong.sh NAME FRAMES SHOT_EVERY [args...]` | the same on the current display, fresh save folder |
| `runsave.sh NAME FRAMES SHOT_EVERY [args...]` | starts from a copy of the save folder `$SWV_RUN_DIR/save_ep1` |
| `gslg3.sh NAME FRAMES GDBSCRIPT ARGSFILE [args...]` | runs battle 2001 under gdb with a script of breakpoints |
| `g10.gdb` | gdb script: logs the calls of the battle event-script instructions |
| `args40.txt`, `argsb.txt`, `argse.txt`, `argsf.txt` | frame-scheduled `--input` sequences from before `--autostart` existed (title → New Game → first scenes / first battle) |
| `dectex.py TEX [TLUT1 [TLUT2]] OUT.png` | decodes a CI4 / CI8 texture dumped by `SWV_DUMP_TEX` (`tex_*.bin`) with its palette(s) (`tlut_*.bin`) to a PNG; size and formats are read from the file names. Needs ImageMagick |
| `gxsurvey.py LOG TEXDIR SCALE [--frame N] [--out FILE.jsonl]` | reads a frame dumped with `SWV_DUMP_VERTS=1` and `SWV_DUMP_TEX` and lists, for every magnified upright 2D rectangle, what the linear filter blends in on its edges above 640x480 (atlas neighbours, a repeating texture's far edge, tile borders), from the texel data. Needs numpy; `docs/gfx_bridge.md`, "Textures: sprite edges" |
