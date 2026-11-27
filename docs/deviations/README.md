# Deviations from the original (Wii) version

The port aims to behave and look like the Wii release. This file lists every place where it deliberately does
not, why, and how to get the original behaviour back. Add an entry here whenever a new deviation is introduced.
Development aids that are off unless asked for (cheats, autoplay, tracing) are in `docs/controls.md`, not here.

| # | Deviation | Default | Original behaviour |
|---|---|---|---|
| 1 | Soft edges on additive glows | on | `SWV_SOFT_ADDITIVE=0` |
| 2 | Internal resolution above 640x480 | on | `SWV_RENDER_SCALE=1` |
| 3 | Event-CG tile sampling inset above native resolution | on | automatic at 640x480 |
| 4 | Keyboard, mouse and gamepad as one Wii Remote + Nunchuk | on | n/a |
| 5 | Mod data only: movie subtitles and chunk-alignment repair for the fan undub | automatic, never with retail data | subtitles: none without the undub's program patch; repair: the Wii crashes on that data |
| 6 | No HOME Button Menu | always | n/a |

## 1. Soft edges on additive glows (`SWV_SOFT_ADDITIVE`)

**Original:** the game draws every blended object with the alpha test "alpha > 8". On an additive glow with a
low material alpha, that test cuts off the faint outer part of the glow's soft edge, so the glow starts with a
small step (about 3 % of its colour) instead of fading in from nothing. Where the glow pulses, the step moves.
The clearest case is the large blue glow over the lower half of the cockpit event CGs in the first battle: a
faint rounded outline just above the character's shoulders that moves up and down by a few lines. Dolphin at
native resolution shows exactly the same outline; on a sharp, enlarged PC picture it is easier to notice.

**Port:** for additive draws (`SRCALPHA`, `ONE`) that do not write depth, the test "alpha > r" with r <= 16 is
dropped, so the glow fades out to nothing. Implemented in `platform/gfx/src/gx_bridge.cpp`.

**Cost:** the part of each such glow that the Wii discards (below about 3.5 % of its colour) is drawn, so glows
are very slightly larger and brighter than on the Wii. This applies to all additive effects, battle effects
included.

**Comparison** (same frame at 640x480, cropped to the glow's top edge, brightness x4 so the edge is visible):
"off" matches Dolphin to within one level per channel; "on" is the port's default.

![glow edge: off, on, Dolphin](compare_native_boosted.png)

Blue channel down one dark strip across the edge:

| Line (of 480) | 240 | 242 | 244 | 246 | 248 | 250 | 252 | 254 |
|---|---|---|---|---|---|---|---|---|
| Dolphin | 5 | 2 | 7 | 6 | 1 | 17 | 30 | 31 |
| Port, `SWV_SOFT_ADDITIVE=0` | 5 | 2 | 7 | 7 | 1 | 17 | 30 | 31 |
| Port, default | 8 | 5 | 11 | 11 | 6 | 22 | 37 | 38 |

## 2. Internal resolution (`SWV_RENDER_SCALE`)

**Original:** 640x480 frame buffer, displayed 4:3.

**Port:** the picture keeps its 4:3 shape (letterboxed or pillarboxed in the window) and is rendered at the
smallest whole multiple of 640x480 that covers it, then scaled once to the window. Whole multiples keep effects
that feed the previous frame back into the next one (story-scene fades) exact. Without the variable the multiple
is at most 6. `SWV_RENDER_SCALE=N` fixes the multiple (1 = native), `SWV_RENDER_SCALE=0` renders at the window's
own size. Implemented in
`platform/gfx/src/vi.cpp`.

## 3. Event-CG tile sampling

**Original:** event CGs are drawn as 64-texel cells of shared 256x256 atlases with linear filtering, edge to
edge. At 640x480 the neighbouring cell contributes about 3 % to a cell's edge pixels.

**Port:** above native resolution that bleed would grow into a visible line on every cell border, so each
cell's texture coordinates are pulled in by the amount its edge pixel centres have moved outwards. At 640x480
the inset is zero. Implemented in the decomp (`src/auto/text_800AC25C.c`, `TARGET_PC`).

## 4. Input devices

**Original:** Wii Remote + Nunchuk, or Classic Controller.

**Port:** the game always sees a Wii Remote + Nunchuk; keyboard, mouse and any gamepad all feed it at the same
time (bindings in `docs/controls.md`). `SWV_WPAD_DEVICE=classic` forces a Classic Controller.

## 5. Fan undub data: movie subtitles and chunk-alignment repair

Neither applies to retail data; both are decided by the data that is read, not by a build or run option.

**Movie subtitles.** The Wii program still runs the PS2 movie-subtitle logic but its draw function is empty,
and the retail subtitle table has no text. The undub adds the text and patches a draw routine into `main.dol`.
The port has the same routine (`GnuMovie_Phase3Pre` in the decomp's `src/auto/text_800BC65C.cpp`, `TARGET_PC`)
and uses it only when the movie text table loaded from `firstread.bin` contains text. This is the patched
Wii's behaviour (compared with Dolphin running the undub image), so it is a deviation only from the
*unpatched* program, which would show nothing.

**Chunk-alignment repair (workaround for defective mod data).** The first build of the undub image (ISO SHA-1
`6b6a95e9...`) contains 42 files in which a rewritten text table (GTPA chunk) is not padded to 16 bytes, so every later chunk
is misplaced. The original program cannot read them: on the Wii, every battle logs
`[Error][SLG][Garden] Fail _solveArmsR()` and then reads through a NULL pointer in
`SlgArmsSystem_CreateResourceInGarden` (exception on hardware and in Dolphin with MMU emulation). The port puts
the missing padding back when such a file is opened (`platform/cri/src/chunk_repair.cpp`, one log line per
file). The repair acts only on a chunk file whose size is not a multiple of 16 and that has an unpadded GTPA
chunk; run over the whole retail tree it changes no file (3,100 chunk files; the 12 retail files with an odd
size have no such chunk). Original behaviour: with that data, the crash. The defect is fixed at its source in
the undub's `namefix.py`; data built with the fix is not touched by the repair. The undub's reference image was
rebuilt with it (ISO SHA-1 `bc8462d844c1ec7c16c60eb492e9f7456398ecc3`; since then once more for the tutorial
movies, current reference `b9fbf3bd687fae1b4048f74f7b303d21a66a9156`, or
`e84946a9408b0cdabdc4c34b8fe19e70569c5678` when made with the Japanese PS2 release as a third disc, which
differs in the sound track of movie mv3320 only): with those images the repair never
triggers, and the repair stays for images made with the first kit.

## 6. No HOME Button Menu

**Original:** HOME opens the Wii's HOME Button Menu (return to the Wii Menu, reset, remote settings) and pauses
the game.

**Port:** there is no such menu. The library behind it is replaced by stubs that report a menu closed at once
(`platform/rvl/src/hbm_stub.c`), so after HOME (Backspace, Guide) the game goes straight back to play (as read from the code; not looked at in a run). To pause, use the game's own
system menu (Plus); to leave, close the window, which takes the game's own power-off path.

## Not listed: what a PC needs instead of a Wii

Replacements of the console itself are not counted as deviations: save data is a folder instead of the Wii's
system memory (same files; `docs/windows_build.md`, "Where the Windows build keeps things"), the system settings
the game asks for (language, sound mode) are fixed defaults with overrides (`docs/controls.md`, reference), and
the Wii Remote's speaker, which the game does not use, does not exist.
