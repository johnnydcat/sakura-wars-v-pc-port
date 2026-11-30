# Deviations from the original (Wii) version

The port aims to behave and look like the Wii release. This file lists every place where it deliberately does
not, why, and how to get the original behaviour back. Add an entry here whenever a new deviation is introduced.
Development and testing aids that are off unless asked for (cheats, autoplay, tracing, `tools/save_unlock.py`) are
in `docs/controls.md` and `tools/README.md`, not here. Entries are numbered in the order they were added.

| # | Deviation | Default | Original behaviour |
|---|---|---|---|
| 1 | Lighting: soft edges on additive glows | on | PC settings "Lighting: Wii original", `lighting=wii`, or `SWV_LIGHTING=wii` |
| 2 | Internal resolution above 640x480 | on | PC settings "Internal resolution: 1x", or `SWV_RENDER_SCALE=1` |
| 3 | Above native resolution: 2D pictures (backgrounds, event CGs, character sprites, the still scene behind battle events) filtered across their tile borders; sprite edges kept from blending with the next sprite of their texture atlas | on | automatic at 640x480; `SWV_TILE_STITCH=0` at any resolution (`SWV_SPRITE_CLAMP=0`: the sprite part only) |
| 4 | Keyboard, mouse and gamepad as one Wii Remote + Nunchuk | on | n/a |
| 5 | Mod data only: movie subtitles and chunk-alignment repair for the fan undub | automatic, never with retail data | subtitles: none without the undub's program patch; repair: the Wii crashes on that data |
| 6 | No HOME Button Menu and no "HOME not available" icon; HOME opens the PC settings | always | n/a |
| 7 | "PC Settings" screen (HOME, F1) and its label on the game's Options screen | available; changes nothing until used | do not open it; the label cannot be turned off |
| 8 | Volume settings: master, voices, music, sound effects, movies | 100 % each = the original mix | leave them at 100 % |
| 9 | Two installed game versions (US Wii release / undub) chosen by a setting | the version installed first; a one-image installation has no choice | install one image |
| 10 | Stick dead zone setting | "Standard" = the input handling as before | leave it at Standard |
| 11 | Above native resolution: the game's text (its font) drawn with sharp edges; the copies that make a text outline joined into one band | on, with the solid outline | automatic at 640x480; PC settings "Text edges: Original", or `SWV_TEXT_EDGES=0` |
| 12 | Free (360-degree) walking on the free-movement maps | on | PC settings "Map walking: Original (Wii)", `map_walk=original`, or `SWV_MAP_WALK=original` |
| 13 | The Wii Remote wrist-strap screen at start-up is not shown | on | `SWV_STRAP_SCREEN=1` |
| 14 | Lighting: the PS2 version's glare (glare mode 0) on the main menu's ring of lights | on | PC settings "Lighting: Wii original", `lighting=wii`, or `SWV_LIGHTING=wii` |

## 1. Lighting: soft edges on additive glows (`SWV_LIGHTING`)

The PC setting "Lighting" groups what the port does to the lighting beyond the Wii: this entry and entry 14.
"Corrected" (the default) turns both on, "Wii original" both off. The setting was called "Glow edges" (Soft / As
on the Wii, `soft_glow=1|0`, `SWV_SOFT_ADDITIVE=1|0`) while this entry was its only part; the old key and
variable are still read.

**Original:** the game draws every blended object with the alpha test "alpha > 8". On an additive glow with a
low material alpha, that test cuts off the faint outer part of the glow's soft edge, so the glow starts with a
small step (about 3 % of its colour) instead of fading in from nothing. Where the glow pulses, the step moves.
The clearest case is the large blue glow over the lower half of the cockpit event CGs in the first battle: a
faint rounded outline just above the character's shoulders that moves up and down by a few lines. Dolphin at
native resolution shows exactly the same outline; on a sharp, enlarged PC picture it is easier to notice.

**Port:** for additive draws (`SRCALPHA`, `ONE`) that do not write depth, the test "alpha > r" with r <= 16 is
dropped, so the glow fades out to nothing. Implemented in `platform/gfx/src/gx_bridge.cpp`. Part of the PC
setting "Lighting" ("Corrected / Wii original", `lighting=` in `sakurawars5.ini`); the environment variable
wins over the file.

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
| Port, `SWV_SOFT_ADDITIVE=0` (now `SWV_LIGHTING=wii`) | 5 | 2 | 7 | 7 | 1 | 17 | 30 | 31 |
| Port, default | 8 | 5 | 11 | 11 | 6 | 22 | 37 | 38 |

## 2. Internal resolution (`SWV_RENDER_SCALE`)

**Original:** 640x480 frame buffer, displayed 4:3.

**Port:** the picture keeps its 4:3 shape (letterboxed or pillarboxed in the window) and is rendered at the
smallest whole multiple of 640x480 that covers it, then scaled once to the window. Whole multiples keep effects
that feed the previous frame back into the next one (story-scene fades) exact. Without the variable the multiple
is at most 6. `SWV_RENDER_SCALE=N` fixes the multiple (1 = native), `SWV_RENDER_SCALE=0` renders at the window's
own size. Implemented in
`platform/gfx/src/vi.cpp`. Also a row of the PC settings ("Internal resolution: Automatic, 1x … 6x",
`render_scale=` in `sakurawars5.ini`); the environment variable wins over the file.

## 3. Tile borders of 2D pictures, edges of atlas sprites (`SWV_TILE_STITCH`, `SWV_SPRITE_CLAMP`)

**Original:** every 2D picture of the story parts (backgrounds, event CGs, the standing characters and their
faces) is stored as 256x256 texture pages of 64x64-texel cells and drawn cell by cell with the linear filter.
Most pictures are drawn with each cell bound as a texture of its own, clamped at its edges; some (pictures
that contain a piece with an odd number of corners) are drawn straight out of the pages, where the cell next
door is some unrelated part of the picture. At 640x480 a screen pixel sits on a texel centre, so the filter has nothing
to blend and neither the cuts nor the neighbouring cells can be seen.

**Port:** above 640x480 the filter blends neighbouring texels everywhere except across a cell border. With
clamped cells the outer half texel of each cell is flat and the picture jumps from one cell's last texel to the
next cell's first: at 6x a one-pixel step on a 384-pixel grid over every background, and a visible rectangle
around every face (a face is a separate picture set into the body or the CG). Out of whole pages the wrong
neighbour bleeds in instead, a line on every border. So when the picture is rendered larger than 640x480, each
cell is drawn from a copy that carries a one-texel border of the texels that lie next to it *in the picture*,
taken from the neighbouring cell of the same picture, or of another picture with the same palette in the same
place: where the two overlap (a face set into the hole of an event CG) only if both texels are opaque, where
they lie side by side (a character's face next to the cells of the body) whatever the texel is. The cell's own texels are sampled in exactly the same
places; only the filter now sees the right neighbour. Where a cell has no neighbour (the picture's edge, the
outline of a character) the border repeats the cell's own edge, which is what the clamp did. Implemented in
`platform/gfx/src/stitch.cpp` (the copies) and in the decomp under `TARGET_PC` (`src/auto/text_800AC25C.c`
`DivCg_Stitch_PC`, `src/auto/text_803926FC.c` list node 0x58).

The same goes for the one kind of picture that is not on the disc: while a story event runs inside a battle,
the scene behind it is a still, the frame buffer copied at half width (320x448 texels, RGBA8), cut into 64x64
and 32x32 cells and drawn like any other picture at twice its width. Its clamped cells show at 640x480 too, in
principle (a quarter of the colour step on one pixel column every 128 pixels); at 6x it was a visible grid over
the whole screen behind every battle dialogue. Above 640x480 its cells get the same copies.

At 640x480 the game's own cells are drawn (the copies are not made). `SWV_TILE_STITCH=0` draws them at every
resolution, which shows the grid again.

A piece drawn out of a page that is not an upright, evenly mapped cut of whole texels (none is known) keeps
the earlier measure: its texture coordinates are pulled in by the distance its edge pixel centres have moved
outwards, so that the neighbouring page content does not bleed in. That removes the line but leaves the flat
half texel along that piece's edges.

**Sprites.** Everything else that is 2D (windows, gauges, buttons, portrait frames, the battle interface,
fonts) is drawn as upright rectangles cut out of texture atlases, with the screen's own (orthographic)
projection; nothing drawn in a perspective projection (the 3D scenes, their effect cards and billboards) is
touched. At 640x480 a pixel centre is a texel centre.
Above, the outer half texel of a rectangle blends with the texel beyond its edge in the atlas. Mostly that is
harmless or even right (transparent texels; the same drawing going on, where the atlas was packed with a row of
surroundings or the next rectangle continues the texture), but where the texel beyond belongs to another
sprite, a line of that sprite's colour runs along the edge (the lit segments of the stick LIPS window's gauge, the
medal on the portrait frame, some glyph cells). The port draws such a rectangle so that the filter
stays inside the sprite on that edge (the outer half texel shows the edge texel, as at 640x480), and only
there: an edge is treated this way only if it is magnified, sits on a whole texel, is not continued by the
rectangle next to it on screen, and the step from its edge texels to the texels beyond is large both in
absolute terms and against the step to the next texels inside. Implemented in
`platform/gfx/src/sprite_clamp.cpp`; `SWV_SPRITE_CLAMP=0` turns this part off alone.

**Measured** (`docs/bringup.md`, "Session 14 — seam" and "Session 15 — seam2"): the colour step across a tile border, relative to the
steps between neighbouring pixels around it, is 5 to 27 at 6x with the game's tiles and 0.9 to 2.2 (no
different from the rest of the picture) with the port's.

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

**Port:** there is no such menu. HOME (a gamepad's Guide button, Backspace) opens the port's PC settings screen
instead (deviation 7), which holds the game and has an "Exit game" button. The game itself no longer reacts to
the button (`GnkHbm_Calc`, `TARGET_PC`): the preparation for the menu (pausing and muting all sound, pointer
on) does not run, and the "HOME not available" icon, which the Wii fades in when HOME is pressed during
movies or saving, is never shown; the screen opens there too. That is safe because the screen only
stops the game between two frames and cannot leave the game behind its back: exiting goes through the game's
own shutdown, which waits for a save in progress (`docs/options.md`, "HOME" and "Exit game"). The library
behind the menu is replaced by stubs (`platform/rvl/src/hbm_stub.c`), which are not reached.

## 7. PC Settings screen

**Original:** one Options screen (text speed, text advance, sound, voice, rumble, ringtone), stored with the
save.

**Port:** that screen is unchanged and still stores its values with the save. The port adds a second screen for
what belongs to the PC installation: display mode (window / borderless fullscreen; also F11 and Alt+Enter),
internal resolution (deviation 2), glow edges (deviation 1), text edges (deviation 11), VSync, the graphics backend
(Windows), the volumes (deviation 8), the stick dead zone (deviation 10), map walking (deviation 12), the game
version (deviation 9) and an "Exit game" button. It is drawn by the port with Dear ImGui, not
with game art, opened with HOME (deviation 6), F1, both stick buttons of a gamepad held, or from the game's
Options screen (Minus, or a click on the "PC settings" label the port draws in that screen's empty lower left
corner), and holds the game while it is open: the game's main loop does not run, movies stop, streamed
music and voices go on. Its values are kept in `sakurawars5.ini`. Everything else about it: `docs/options.md`.

Two things are visible without opening it: the label on the game's Options screen, and that the game does not
advance while the screen is open (there is no such pause on the Wii outside the HOME menu). The game's code has
two changes for it (`SysOption_State3` calls the port; `GnkHbm_Calc` ignores HOME; `TARGET_PC`). "Exit game" on
the screen is the window's close button with a question in front.

## 8. Volume settings

**Original:** no volume controls besides "Voice ON / OFF"; levels are fixed by the game.

**Port:** five gains, 0 to 100 %: master, voices (the game's two voice players), music (its BGM player), sound
effects (everything from the sound archive) and movies (their sound tracks). They are applied in the port's
mixers, ramped over 20 ms when changed. At 100 % a gain is not applied at all, so the default output is sample
for sample the output without this feature (offline renders of the previous and the current build are
byte-identical; `docs/bringup.md`, "Session 13 — opt"). The gains only attenuate.

## 9. Two game versions in one installation

**Original:** one disc, one set of data.

**Port:** the installer can install the US disc image and an undub image together: one complete data tree and
a folder with the 325 files of the other image that differ. The setting "Game version" (PC Settings) chooses
which set the game reads, as a whole: either the pure tree of the US release, or the tree with every file of
the undub (Japanese voices, Japanese movie sound, original names in text and artwork, movie subtitles). The
choice is fixed when the program starts; nothing is mixed, and an incomplete folder is not used at all. With
one image installed the game reads exactly that image's data, as before. What the undub data itself changes on
screen is deviation 5. Design and file layout: `docs/options.md`, "B.2 Game version".

## 10. Stick dead zone

**Original:** the Nunchuk's stick as the Wii reports it; the game ignores each axis below 37.5 % where it
reads directions.

**Port:** a gamepad's stick is not a Nunchuk's, and worn sticks drift. "Standard" ignores the stick while it is
within 24.4 % of the centre, all around, and passes it unchanged beyond (the size of aurora's own cut, which used
to be applied to each axis on its own and so also dropped the small component of a push just off an axis; made
round in session 19, where it showed in free map walking; the game's own per-axis handling, which decides
menus and directions, is far coarser, so nothing else changes). A value of 0–50 % replaces that, for the left stick, by a round dead zone
with the remaining travel rescaled to the full range, and uses the same percentage per axis for the pointer
stick. The game's own handling is untouched. `docs/options.md`, "Controller".

## 11. Sharp text edges (`SWV_TEXT_EDGES`)

**Original:** all text of the game (messages, movie subtitles, choices, menus drawn as text, the text log, names
in it) comes from one font: glyphs of 20x24 texels with four levels of coverage, kept in two 4-bit textures (an
atlas of the ASCII characters and a cache for the others) whose palette is white with a ramp of alpha. A glyph
is drawn as a 15x18 rectangle at 640x480 with the linear filter; an outline, where a text style has one (movie
subtitles), is the same glyph drawn eight more times 2 pixels off in each direction in dark grey at 70 % alpha,
under the glyph; a drop shadow is one such copy. At 640x480 that is the Wii's look. At a higher internal resolution
the same 20x24 texels are magnified (4.5 screen pixels per texel at 6x), so every edge is a ramp several pixels
wide: the letters look out of focus, and the outline is a soft dark smear with lighter streaks where the copies do
not overlap. Dolphin at 6x shows exactly this (`docs/bringup.md`, "Session 17 — sub").

**Port:** above 640x480 the alpha of the font textures is treated as a coverage ramp: after the linear filter,
the point where it crosses one half becomes an edge one output pixel wide, at any magnification. The glyph shapes
are the font's (the edge sits where the filtered alpha is one half, the middle of the original ramp, so letters keep
their weight), the colours, the outline method and the drawing order are the game's. Copies that belong to an
outline (a style with two or more copies) are widened by half a texel before their edge is drawn, so that the eight
copies join into one evenly dark band instead of showing as separate stamps; a single shadow copy is drawn like the
glyph. Before / after at 6x: soft letters in a blurred halo, against crisp letters in a crisp dark outline whose
outer rim is a little lighter where only one copy covers it (the same 70 % alpha as on the Wii). The outline is
slightly darker on average (mean brightness of the subtitle band 175 against 186 of 255 on the measured line),
because the streaks between the copies are now covered.

**Solid outline (the default).** With Sharp, an outline is still the game's eight translucent
copies: crisp, but each copy can be made out, darker where two or three overlap and with a lumpy rim. "Text edges:
Sharp, solid outline" (`text_edges=solid`, `SWV_TEXT_EDGES=solid`; "Sharp" alone, `text_edges=sharp`, keeps the
translucent copies) changes what the text draw puts out for an
outline, above 640x480 only: the copies are opaque instead of 70 %, so overlaps cannot be seen, and for the
eight-copy style (the movie subtitles) there are sixteen copies on a circle of the same 2-pixel radius instead of
eight on a square, which makes the rim round and even. The result is one dark border of a single colour (the
outline's own colour, RGB 0x181818) around the letters. It departs from the Wii in two visible ways: the movie no
longer shows through the border, and the border's corners are rounder and its diagonal reach shorter (2 pixels
instead of 2.8). Text that fades (a per-character fade, or a faded text group) would show the overlaps again while
it is translucent; the movie subtitles appear and disappear within one frame, so they never do.

Only the two font textures are touched: the game's font registers their texel buffers with the graphics bridge
(decomp `TARGET_PC`), and the text draw marks which of its quads are outline copies. Art that shows text (title
and main menu, Options, name plates, the battle interface) is pictures and stays as it is. At 640x480 nothing is
changed (identical frames). Implemented in `platform/gfx/src/gx_texobj.cpp`, aurora patch
`cmake/patches/aurora-0005-text-alpha-edges.patch` (the shader), and in the decomp `src/Izumi/text_80363E1C.c`,
`src/auto/text_800B8F94.c`, `text_8036E288.c`, `text_803926FC.c`. Also a row of the PC settings ("Text edges:
Sharp / Original", `text_edges=` in `sakurawars5.ini`); the environment variable wins over the file.
Details: `docs/gfx_bridge.md`, "Textures: text edges".

Since session 21 the sharp edge is checked at every start with a test card drawn through the same shader; if the
check fails, or if the font's palette would make sharp text vanish, the text is drawn as Original for that run
and the log says why ([options.md](../options.md), "Start-up check of the text edges"). The same session fixed the
Windows build's font palette (its alpha stopped at half: the text was faint with Original and broken with Sharp),
which was a compiler difference in the port, not a deviation.

## 12. Free walking on the maps (`SWV_MAP_WALK`)

**Original:** on the free-movement maps (the theatre, the city, "The Free & Easy Day in N.Y.") the host walks
along the stick's vector after the game's pad client has set every axis within 37.5 % of the centre to zero
(`IzPadAxis_ToButtons`, 48 of 128 per axis). Near an axis the walk therefore snaps to it: at full deflection the
host follows the stick only between 22 and 68 degrees of each quadrant, at three quarters only around the
diagonals, at half deflection only along the four axes. It feels like eight directions. A full push 22 degrees
off an axis walks instead of running (the vector left after the cut is shorter than the game's run threshold).
Measured in Dolphin and on PC alike (`docs/bringup.md`, "Session 19 — walk").

**Port:** with "Map walking: Free" (default) the host's stick is read before that per-axis cut and gets one round
dead zone of the same 37.5 % instead: inside it the host stands, outside it the vector is used as it is (angle
and length, not rescaled), so the host walks in the direction the stick points, at every angle. Walk and run keep
the game's thresholds (length 0.2 / 0.93 of the vector): along the axes nothing changes, a full push runs at
every angle, and a part push walks. Only the host's walking on these maps is affected: menus, choices, LIPS, the
Cameratron and battles read the stick through other paths, and the D-pad still gives the game's ±1. The keyboard's
W A S D are digital, so they still walk in eight directions. Implemented in the decomp under `TARGET_PC`
(`AmvPuppet_UpdatePad`, text_801F3EF4.cpp; the pad client keeps each axis's value before the cut,
text_8037EDD0.cpp) and the setting in `platform/gfx/src/input.cpp`. "Original (Wii)" restores the game's own
handling exactly; the setting takes effect at once.

## 13. No wrist-strap screen (`SWV_STRAP_SCREEN`)

**Original:** the game starts with Nintendo's safety screen ("Put on and tighten the wrist strap…"), two pictures
shown in turn for up to 20 seconds; any button skips it after the first second.

**Port:** the screen is not shown: there is no Wii Remote to strap on. The game's start-up task still loads the
two pictures and then goes straight to its end state without drawing them, so everything after it (the save
check, the logos) runs as before. Implemented in the decomp under `TARGET_PC` (`SysStrap_Phase2Pre`,
text_800E0908.cpp), asked from `swv_pc_skip_strap_screen` in `src/main/main.cpp`. `SWV_STRAP_SCREEN=1` shows the
screen as the Wii does.

## 14. Lighting: the PS2's glare on the main menu (`SWV_LIGHTING`)

**Original:** the main menu (the oval with New Game ... The Free & Easy Day in N.Y.) has a ring of small round
lights around its rim whose brightness runs round the ring. On the Wii they are dim discs. The PS2 version draws
the same lights, from the same data (the menu's file `mainmenu.dia` is byte for byte the same on the PS2 disc and
the Wii disc), and on top a glare: each light gets a bright halo, the halos blur into each other and trail
behind the running brightness, which reads as "orbs moving round the rim".

How that was established. A GS dump of the PS2 menu (PCSX2, software renderer) holds every draw of a frame with
its GS state. The lights are the same quads with the same texture and the same additive blend as on the Wii,
and the PS2's vertex colours are the Wii's halved (the PS2 counts 0x80 as 1.0): same brightness. After the
scene the PS2 game draws a glare. It shrinks the frame into a 128 x 128 buffer, taking only pixels whose frame
alpha is below 0x59 (an alpha test); blurs that vertically and horizontally with weights 0.3 x (1 - i/n); mixes
in the previous frame's glare with alpha 0.9 (the trail); adds the result over the whole screen; and keeps it
for the next frame. The frame alpha says which pixels are glow sources. On the PS2 each draw writes its source
alpha there, or at least 0x80 when the draw has the GS's FBA bit set; the frame is cleared to 0x80. On the menu
only the lights and the sparkles round the rim have FBA clear.

The Wii program has the same routine (`IzGlare_Draw`, called through the menu's Abk action 624 and
`HyEnv_AddGlareFilter`, with the PS2's parameters 25 / 0.3 / 0.7 / 0.9). Its mode 0, the one the menu asks
for, selects the sources by frame alpha, and the Wii version returns at once for that mode. The Wii's frame
buffer has no alpha (RGB8) and the GPU has nothing like FBA. The FBA flag itself survives in the Wii program:
it is bit 22 of the draws' attribute word, which `fn_8039D3AC` stores into the render state block. On the PS2
that block went to the vector unit (`fn_8039B314`); on the Wii that function is empty.

**Port:** with "Lighting: Corrected", in a frame in which the main menu asks for the mode-0 glare, the port
records the PS2's frame alpha in the otherwise unused alpha channel of the frame buffer. Every draw writes its
source alpha, or 1.0 when its attribute has bit 22 set; clears write 1.0; the colours drawn do not change. The
glare's capture of the frame keeps that alpha, and `IzGlare_Draw` runs mode 0. It uses the PS2's factors as
measured in the dump: threshold 0.7, blur weights without the Wii's extra 0.7, taps counted over the full frame
height, the previous glare and the final add at full strength. Modes 1 and 2 keep the Wii's factors, as before.

- Code: `cmake/patches/aurora-0008-ps2-frame-alpha.patch` (`GX_AURORA_SET_PS2_FRAME_ALPHA`),
  `platform/gfx/src/gx_bridge.cpp` (`swv_gfx_ps2_*`).
- Decompilation, `TARGET_PC` only: `HyEnv_AddGlareFilterEntry`, `HyEnv_RenderEntries`, `fn_8039D3AC`,
  `IzGlare_CaptureEfb`, `IzGlare_Draw`, and `SysMainMenu_ctor` / `_dtor`, which allow it while the menu exists.
- Frames that do not ask for the glare are drawn exactly as before.

**Resolution:** the glare buffer is 128 x 128 logical pixels, as on the PS2. Like every other EFB region it is
rendered at the internal resolution (at 6x a 768 x 768 region), and the blur offsets are in logical pixels, so the
glow covers the same part of the picture at every resolution. Above 1x the PS2's taps, one logical pixel apart,
would leave gaps between the shifted copies (stripes at 6x). The taps are therefore 1/scale apart, and their
weights are scaled so that each blur pass keeps the total weight of the 1x blur. Measured on the main menu, the
glare adds on average about 85 % as much brightness at 6x as at 1x (the sources are sampled more finely).

**Other scenes:** the game's data has more glare actions of mode 0, found by a scan of the disc's Abk files for
action 624 records. They are listed below. They could not be compared with the PS2 (there is no PS2 save near them). The
glare is restored in them all the same (owner's decision after looking at the fog map and the lava field);
`SWV_PS2_GLARE=menu` (development) keeps it to the main menu:

- the free-movement maps `am_map001_002`, `am_map002_002`, `am_map003_002`, `am_map004_002` and
  `am_map006_002`;
- the battle event `glare_ev05_00` (battle 5);
- the battle 7 map (`slg_map_07_00`, `vmap07_00_00`);
- the battle 9 map `slg_map_09_01`.

Seen with it: the fog free-movement map (sequence 1074) is softened a little; the lava field of battle 8
(`slg_map_07_00`) gets a grey-orange veil over the whole picture, 30 to 45 % brighter on average. The battle 5
events and the `09_01` map have not been reached by anyone yet.

**Cost:** only while a glare of mode 0 runs: one more full-screen EFB capture with alpha, and the glare's passes on a 128 x 128
region. Measured unthrottled on the menu (RX 7900 GRE, Vulkan, Linux): 0.70 → 0.81 ms per frame at 1x, and
0.74 → 2.38 ms at 6x. The new pipelines, which also write alpha, are in `pso_list.txt`.

## Not listed: what a PC needs instead of a Wii

Replacements of the console itself are not counted as deviations: save data is a folder instead of the Wii's
system memory (same files; `docs/windows_build.md`, "Where the Windows build keeps things"), the system settings
the game asks for (language, sound mode) are fixed defaults with overrides (`docs/controls.md`, reference), and
the Wii Remote's speaker, which the game does not use, does not exist.
