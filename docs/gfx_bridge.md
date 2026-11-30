# swv_gfx: the game-ABI GX / VI / TPL / MTX / input bridge to aurora (workstream F)

Status (2026-11-25): `platform/gfx` builds as `libswv_gfx.a` (i686) and defines **every** GX, VI,
WPAD/KPAD, TPL and MTX symbol in `docs/unresolved_symbols.txt` (81 + 9 + 21 + 3 + 17, plus extras for
nw4r/HBM-style callers). `tools/gfx_test` draws real disc textures through it on Vulkan/RADV at 59.97 fps,
including textures converted by the game's own HTX converter, FIFO-style vertex writes with no `GXEnd`,
indexed arrays, a runtime-built display list, an EFB copy used as a texture and a texture rewritten in place
every frame. A whole-game IR check finds 13 remaining call sites whose arguments do not match the SDK ABI;
they need decomp fixes (see "Open problems").

**Later state (2026-11-27).** The text below is the workstream's report from before the game ran; the design
still holds. What changed since, with the details in `bringup.md`: the game links and runs through this bridge
(top-level build `build-g`); the 13 mismatched call sites and the HTX converter byte order are fixed in the
decomp (`sdk_abi_check.py`: 0 mismatches); the decomp edits are committed on `pc-port`; the input device policy
changed (always Wii Remote + Nunchuk, see "Input"); EFB copies can be read back by the CPU
(`swv_gfx_copy_readback`, Cameratron photos); the picture is fitted 4:3 and rendered at an integer multiple of
640x480 (`SWV_RENDER_SCALE`, `vi.cpp`); `screenshot.cpp` saves the game picture by GPU readback
(`swv_gfx_screenshot`); the tiles of the game's 2D pictures are stitched above 640x480 (`stitch.cpp`, see
"Textures: tile stitching"). Environment switches read here: `SWV_RENDER_SCALE`, `SWV_LIGHTING` / `SWV_SOFT_ADDITIVE`, `SWV_PS2_GLARE`,
`SWV_TILE_STITCH`, `SWV_TEXT_EDGES` (`docs/deviations/README.md`), `SWV_WPAD_DEVICE`, `SWV_TRACE=gx|input`, `SWV_DUMP_PRIMS=N[-M]`,
`SWV_DUMP_TEX=DIR` (with a dump frame: raw texel data of each loaded texture); the full list is in
`docs/controls.md`.

![gfx_test, synthetic textures, fixed converter](img/gfx_test_synthetic.png)

`tools/gfx_test --synthetic` (generated textures only, so no game art in the repo). Top row: a generated
big-endian TPL (C8 + RGB565 TLUT) bound by `TPLBind` and drawn with s16/u8 pipe writes; a PS2-style PVRT
chunk (C8 + 256-entry 32-bit CLUT) converted by the game's `IzTexInfo_InitFromPvrt`/`IzTexConv_*` and drawn
with the game's two-stage TEV setup (two IA8 TLUTs, swap tables, konst colours); the same image through the
converter's RGBA8 path. Middle: the converter's 16-bit path (garbled, see "Byte order"), a small TPL. Bottom:
indexed-array mesh (left) and display-list mesh (right), the EFB copy of the top-left quad, the in-place
animated texture, a wide TPL. `img/gfx_test_synthetic_unpatched_converter.png` is the same frame with the
decomp's converter as it was before the byte-order fix: the RGBA8 panel has R/B swapped and alpha taken from the wrong byte. Screenshots
with disc textures (wrist-strap TPL, a bromide HTX) are not kept in the repo.

## Layout

| Path | What |
|---|---|
| `platform/gfx/CMakeLists.txt` | `swv_gfx` static lib, the aurora rename step, `swv_aurora::*` imported targets |
| `platform/gfx/include/swv/gfx.h` | PC-side API for G and E (`swv_gfx_init`, `swv_gfx_invalidate_range`, exit callback, stats) |
| `platform/gfx/src/bridge.hpp` | internal header: renamed aurora headers + the `SWV_GAME` export macro |
| `platform/gfx/src/gx_vertex.cpp` | auto-`GXEnd`, the write-gather pipe (`swv_wgp_*`), VCD/VAT shadow, deferred `GXSetArray`, display lists |
| `platform/gfx/src/gx_texobj.cpp` | 32-byte `GXTexObj` / 12-byte `GXTlutObj` + side table, texture invalidation |
| `platform/gfx/src/gx_bridge.cpp` | the other GX entry points, `GXSetFog`, `GXGetDither`, render-mode data |
| `platform/gfx/src/vi.cpp` | VI, `swv_frame_present`, 59.94 Hz pacing, retrace callbacks, window events, 4:3 fit and render scale |
| `platform/gfx/src/screenshot.cpp` | `swv_gfx_screenshot`: EFB readback at `GXCopyDisp`, PNG through vendored `stb_image_write` (`third_party/stb`) |
| `platform/gfx/src/stitch.cpp` | `swv_gfx_stitch_*`: copies of picture tiles with a border of their neighbours' texels, for filtering across tile borders above 640x480 |
| `platform/gfx/src/sprite_clamp.cpp` | above 640x480: upright sprites cut out of a texture atlas are drawn so that the filter does not blend in what lies beyond their edge in the atlas |
| `platform/gfx/src/tpl.cpp` | `TPLBind` / `TPLGet` / `TPLGetGXTexObjFromPalette` |
| `platform/gfx/src/mtx.cpp` | `PSMTX*`/`PSVEC*`/`PSQUAT*`/`C_MTX*` wrappers, `C_MTX44Inverse`, `PSMTX44Scale` |
| `platform/gfx/src/input.cpp` | KPAD/WPAD (0xB0 `KPADStatus`), WENC/WUD/PAD stubs |
| `platform/gfx/tools/aurora_rename.py` | renames aurora's SDK symbols to `aurora_<name>` in copies of its archives |
| `tools/gfx_test/` | test program, `sdk_abi_check.py`, `wgpipe_rewrite.py`, `ninja_link_libs.py` |
| decomp `include/revolution/gx_wgpipe.h` | `SWV_WGP_*` macros used by the rewritten FIFO stores (TARGET_PC only) |

## Design

### Symbol ownership: aurora's SDK names are renamed

aurora exports `GXInitTexObj`, `KPADRead`, `GXSetArray`, ... with its own ABI; the game calls the same names
with the Wii ABI. The bridge owns the plain names and calls aurora under `aurora_<name>`:

1. `platform/gfx/tools/aurora_rename.py` (run at build time, `llvm-objcopy --redefine-syms`) lists every
   global symbol defined in the aurora archives that has an SDK prefix (`GX`, `GD`, `VI`, `PAD`, `SI`, `MS`,
   `WPAD`, `KPAD`, `MTX`, `C_MTX`, `C_VEC`, `C_QUAT`, `PS{MTX,VEC,QUAT}`, with `__` variants; 541 symbols
   today) and writes renamed *copies* of all aurora archives. Definitions and references are renamed
   together, so aurora's internal calls stay inside aurora. `aurora_initialize`, `aurora_update` & co., `OS*`,
   `DC*`, `AR*`, `CARD*` are not renamed.
2. The same script writes `swv_aurora_names.h` (`#define GXBegin aurora_GXBegin`, ...). Bridge TUs include it
   before aurora's headers, so inside the bridge `GXBegin(...)` is aurora's function with aurora's types.
3. Game-facing functions are defined with `SWV_GAME(ret, name, params)`: a C++ function `swvg_<name>` with
   the assembler label `name` (`__asm__(__USER_LABEL_PREFIX__ "name")`). The stringisation is applied to the
   macro parameter directly, so the rename macro does not reach it. One TU thus sees aurora's types and defines
   the game's symbols; game TUs never see aurora's headers.

Why rename aurora rather than the game: the game is 643 TUs built by `cmake/game.cmake` (workstream A), aurora
is 13 archives; renaming them is one post-build step and needs no change to aurora's sources or patches.

**Linking (workstream G).** In the top-level build (`include(cmake/aurora.cmake)` before `platform/`),
`platform/gfx/CMakeLists.txt` creates IMPORTED targets `swv_aurora::{core,gx,vi,pad,wpad,kpad,os,mtx,card,
si,ms,gd,main}` on the renamed copies, with aurora's link interfaces (third-party libraries unchanged).
`swv_gfx` links `core gx vi pad wpad kpad mtx` as a `$<LINK_GROUP:RESCAN,...>` (aurora_core and aurora_gx
reference each other). **The executable must link `swv_gfx` and must not link any `aurora::*` target**; if it
needs aurora_main/os/card, use `swv_aurora::main` etc. Checked with a configure+generate of a scratch project
(`include(cmake/aurora.cmake)` + `add_subdirectory(platform/gfx)`): the link line contains only the renamed
archives. The full top-level build was not run (it would rebuild Dawn). `tools/gfx_test` uses the second
mode: it feeds `platform/gfx` the prebuilt archives of `build-aurora32` and the third-party link line parsed
from its `build.ninja`, so nothing of aurora or Dawn is rebuilt.

### Object layouts: side tables keyed by the game object

| Object | Game (Wii) | aurora | Bridge |
|---|---|---|---|
| `GXTexObj` | 0x20 | 0x40 | game object keeps the Wii `__GXTexObjInt` layout (`mode0`, `mode1`, `image0`, `image3` = full data pointer, user data, format, TLUT name, flags). A side table (address → aurora object + snapshot of the 32 game bytes + texture epoch) holds the aurora object. If the 32 bytes differ from the snapshot (object copied by value, re-initialised, stack slot reused), the aurora object is rebuilt from the Wii fields (`GXInitTexObj[CI]` + `GXInitTexObjLOD` from the decoded `mode0`/`mode1`). Replaced aurora objects are destroyed (`GXDestroyTexObj`) at the next present, on the GX thread. `GXGetTexObj*` read the game object |
| `GXTlutObj` | 0x0C | 0x28 | same scheme; `loadTlut0` holds the full data pointer |
| `KPADStatus` | 0xB0 | 0x84 | `KPADRead`/`KPADReadEx` read into a 16-entry aurora array, copy 0x84 bytes per sample, zero the rest (offsets are identical up to 0x84) |
| `GXRenderModeObj`, `GXLightObj`, `GXColor`, `Mtx` | — | same | passed through |

`GXInitTexObj*` touch only the side table (mutex), never the FIFO, so other threads may call them.

### Vertex stream: automatic GXEnd and the write-gather pipe

The Wii has no end command: `GXBegin` announces `n` vertices and the CPU pushes exactly `n × vertexSize`
bytes through `0xCC008000`. The bridge

* shadows the VCD/VAT (`GXClearVtxDesc`, `GXSetVtxDesc[v]`, `GXSetVtxAttrFmt[v]`, defaults as `GXInit`) and
  computes the vertex size at `GXBegin` (matrix indices 1 byte; direct: components × size, colours 2/3/4
  bytes by format, NBT 9 components; INDEX8 1, INDEX16 2, NBT3 three indices);
* collects the vertex bytes in GX (big-endian) order from the pipe functions `swv_wgp_u8/u16/u32/f32` and from
  the SDK vertex functions (`GXPosition3f32`, ... are real functions here too);
* when the last byte arrives: scans the indices of every indexed attribute, emits the deferred `GXSetArray`s
  with a size covering the highest index, then replays `GXBegin` + bytes + `GXEnd` to aurora.

Any other FIFO-writing GX call while a primitive is incomplete closes it (zero-padded) and logs; pipe writes
outside a primitive are dropped and logged. `swv_gfx_get_stats` counts both (0 in every test run).

**Arrays.** The game uses the Wii form `GXSetArray(attr, ptr, stride)` (all 5 calls in `IzMesh_Submit`);
aurora needs `(attr, ptr, size, stride, le)` because it copies the array into a GPU buffer. Sizing from the
indices actually drawn needs no decomp edit and is tight. Arrays are passed with `le = true` (see "Byte
order"). Emission is cached per array (pointer, stride, size) and redone after each frame begin.

**Display lists.** `IzDList_BuildIndexed` builds lists at run time (none come from disc), memcpys them and
calls them later with arrays set just before. `GXBeginDisplayList` reserves 32 bytes; `GXEndDisplayList`
appends a trailer (`'SWVD'`, aurora's list size, max index per array attribute) and returns size + 32, which
the game copies along. `GXCallDisplayList` recognises the trailer, sizes the arrays and passes aurora's part
on. A list without trailer gets conservative array sizes (64K entries, clipped to the end of MEM1/MEM2).
aurora's `GXCallDisplayList` copies the list into the FIFO, so the game may free it afterwards.

**The game's direct FIFO stores** (214 lines in 10 files) are rewritten in the decomp under `#ifdef TARGET_PC`
(`tools/gfx_test/wgpipe_rewrite.py`, see "Decomp edits"): `*(volatile T *)0xCC008000 = v;` becomes
`SWV_WGP_<T>(v);` (`SWV_WGP_U8`, `SWV_WGP_U16`, ... in the decomp's `include/revolution/gx_wgpipe.h`) with the same conversion to `T` as the original store.

### GX functions whose game prototypes differ from the SDK

`tools/gfx_test/sdk_abi_check.py build build-gfx32` compiles every game TU (676 units, incl. nw4r's m2c TUs)
and the bridge to clang IR and compares each game call with the bridge definition by argument class
(w = int/pointer, f = float, b = struct by value). Result: 132 bridge functions called from 1273 sites.

* Where **all** call sites agree on an order that differs from the SDK, the bridge takes the game's order
  (on the Wii the int and float arguments travelled in different registers, so the order did not matter):
  `GXSetFog(type, GXColor, startz, endz, nearz, farz)` (3 calls) and
  `GXInitLightDistAttn(light, fn, refDist, refBright)` (4 calls).
* `GXGetDither(u32 *)`: not a Wii SDK export, the game's helper; returns the last `GXSetDither` value.
* Everything else has the SDK signature (`GXColor` by value). The 13 call sites that still disagree are listed
  under "Open problems"; the bridge cannot tell a pointer from a colour, so they need decomp fixes.

### Textures: invalidation and EFB copies

aurora caches GPU textures by aurora object id + data version and otherwise trusts that memory did not change.
The game rewrites textures in place (movie frames: CRI writes GX RGBA8 tiles into the same buffer every frame
and flushes with `DCFlushRangeNoSync`; the converter writes in place). The bridge bumps the aurora data version
(`GXInitTexObjData`) of an object at its next `GXLoadTexObj` when

* `GXInvalidateTexAll` was called since its last load (the game calls it every frame in `IzFrame_Begin`), or
* a DC flush overlapped its data (`swv_gfx_invalidate_range(addr, len)`, to be called by E's
  `DCFlushRange`/`DCFlushRangeNoSync`/`DCStoreRange`).

aurora then re-hashes the texels (xxh3) and re-uploads only if they changed. Same for TLUTs. Verified:
gfx_test's in-place texture animates (stripe phase differs between frames 120 and 150).

EFB copies work in aurora on the GPU, keyed by the destination pointer: a `GXLoadTexObj` whose data pointer
equals a `GXCopyTex` destination samples the copy. Verified with an RGBA8 copy of a 320×240 region drawn as a
texture. `GX_CTF_A8` is supported by aurora (`lib/gfx/tex_copy_conv.cpp`), not exercised by the test. No game
code reads copy destinations on the CPU (workstream D's inference; later found wrong for the Cameratron photos:
`HyTexCapture` copies a `GXCopyTex` destination, which now goes through `swv_gfx_copy_readback(dest)` in
`gx_texobj.cpp`, aurora's asynchronous readback; see `bringup.md`, Session 8 — ep2).

aurora never forgets a copy: its table is keyed by the destination pointer only. When the game frees a copy
buffer and its heap later gives the same address to a texture built on the CPU, every load of that texture
would sample the old EFB copy. On the Wii the CPU's writes simply replace the copied texels. So the bridge
records each `GXCopyTex` destination and its size (from `GXSetTexCopyDst`). When a DC flush or store overlaps
one, the copy is marked stale. The bridge then calls `GXDestroyCopyTex` on the GX thread, at the next
`GXLoadTexObj` or present, outside display-list recording. A new `GXCopyTex` to the same address cancels a
pending eviction. This caused the missing ADV message window after New Game (see `bringup.md`).

`SWV_DUMP_PRIMS=N` also logs every pass-through GX call of frame N with its arguments (`[gx] ...`), plus
`GXLoadTexObj`/`GXLoadTlut` with the object's data pointer, size, format and TLUT entries, so two runs can be
diffed call by call. With `SWV_DUMP_VERTS=1` every immediate primitive is followed by a `[primbt]` line (the
return addresses of who drew it, for `addr2line -f -e sakurawars5`; Linux) and a `[primv]` line (where the
position and the first texture coordinate sit in a vertex, then all vertex bytes), and the primitive logged is
the one drawn, after `sprite_clamp.cpp`; display-list calls are logged as `[gx] GXCallDisplayList` (3D models
are drawn that way). `tools/dev_runs/gxsurvey.py` reads such a dump together with the
textures of `SWV_DUMP_TEX` and lists, for every magnified upright rectangle, what the linear filter blends in on
each of its four edges (see "Textures: sprite edges").

### Textures: tile stitching (session 14)

The game's 2D pictures (`DivCg`: story backgrounds, event CGs, standing characters and their faces) are 256x256
CI8 texture pages of 64x64-texel cells. `DivCg_Draw` has two ways to draw one:

* all strips of the picture are quads (most pictures): the pages are cut into sixteen tiles in memory
  (`IzTex_Split4x4`) and drawn one tile per quad. `HyPrimList_Draw` points the page's image header at the tile
  (`IzTex_SelectTile`), binds it clamped with the linear filter, draws four vertices with texture coordinates
  0..1 and restores the header;
* any strip is another polygon (a triangle fan with an odd number of vertices): the strips are drawn straight
  out of the whole pages with their own texture coordinates.

Above 640x480 the filter cannot blend across a tile border in the first case (a step on every border), and
blends with an unrelated cell of the page in the second (a line on every border). See deviation 3.

`stitch.cpp` builds the replacement: `swv_gfx_stitch_build(tiles, n)` gets one record per tile (the image and
the rectangle of it that is the tile, its palette group, the rectangle it covers in the picture and optionally
the triangle fan inside it that is drawn, whether it belongs to the picture itself or to a "backdrop" picture,
a 256-entry opacity table of its palette) and
returns, per tile of the picture, a CI8 image of (w+2) x (h+2) texels: the tile, and around it the texels that
lie there in the picture. A border texel's position is computed in picture coordinates and looked up in the
tiles that touch the tile; it is taken only from a tile of the same palette group with the same texel pitch and
an aligned texel grid, and from a backdrop tile only if both the tile's edge texel and the found texel are
opaque. Otherwise the tile's own edge texel is repeated (the clamp). The texels stay palette indices, so
palettes (including the game's two-table 32-bit ones), TEV setup and blending are the game's.
`swv_gfx_stitch_refresh` redoes, in place, only the border texels that have no neighbour in the picture itself
(remembered at the build), for when the backdrop pictures change.

Two texel formats are copied: CI8 (every picture of the disc) and RGBA8 (`bpp = 32` in the tile record). The
second is what a picture made from a capture of the screen has: the still scene behind the story events of a
battle is the frame buffer copied to 320x448, cut into 64x64 and 32x32 tiles and drawn by `DivCg_Draw` like any
other picture, at two to one. Their copies are made again when the pages get new texels (a hash of the pages,
`content` in the decomp's table).

A border texel that the picture itself does not provide can come from another picture in two situations.
Where the other picture also covers the edge texel (a face set into the hole of an event CG), its texel counts
only if both are opaque, as before. Where it does not, the two pictures lie side by side there (the tiles of a
face next to the tiles of the body of a standing character) and its texel is taken whatever it is, so an
outline that crosses the border continues as it does between two tiles of one picture (session 15: without
this, hair and collars had a notch of half a texel where they crossed from the face to the body).

Game side (decomp, `TARGET_PC`): `DivCg_Draw` asks `swv_gfx_stitch_enabled()` (render size above 640x480 and
`SWV_TILE_STITCH` not 0) and keeps one set of copies per object and picture number in a small table
(`DivCg_Stitch_PC`; freed in `DivCg_dtor`, least recently drawn first when the table is full). In the first
drawing mode `DivCg_DrawGrid` queues list node 0x58 (`HyPrimList_AddStitchTile_PC`: image pointer, size) with
texture coordinates 1/(w+2) .. (w+1)/(w+2) in place of the tile node; in the second, a strip whose corners
sit where its texture coordinates say (an upright, evenly mapped piece of whole texels: a rectangle, or one
of the fans round a cell's centre with an extra corner on an edge that these pictures contain) gets node 0x58
for the copy of the texel rectangle around it and its texture coordinates mapped into that copy; a strip that
is not gets a node 0x58 without an image, which binds the page again, and keeps the pulled-in texture
coordinates of `DivCg_InsetCellUV_PC`. A strip that is not its whole rectangle passes its fan along, and only
lends the texels inside it. `HyPrimList_Draw` handles 0x58 like the tile node, with the copy as the image.

Backdrops: an event CG has holes where the faces are, and each face is a separate object (one picture per
expression or mouth shape) with the same palette object, drawn in the same place; the standing characters work
the same way. The pictures drawn in the last four presented frames (story scenes inside a battle draw every
second frame) with the same palette object, upright and at the same size, are therefore passed as backdrop,
and a picture's open border texels are refreshed when that set changes, which is every few frames while a
character speaks. Cost, measured over the first story scenes at 6x: a build of a 108-tile background 0.8 ms on
average (once per picture; 6 to 8 ms for the first one of a run), a refresh 0.3 ms. `swv_gfx_stitch_free` keeps a block for three more frames,
because draw lists of the current frame may still point into it. The bridge's texture table sees the copies as
ordinary game textures (same slot, another data pointer), exactly as it sees the tiles.
`SWV_TRACE=gx` logs every build and refresh (`stitch build: ...`), and once per piece every piece of a picture
that is drawn from the game's own texture although stitching is on (`stitch fallback (...)`, with the piece's
corners: a strip that is not an upright, evenly mapped cut of whole texels, a strip or tile without a copy, a
picture without any copy with its texel format). `swv_gfx_stitch_owns(data)` tells the sprite code below that
a texture is one of the copies.

### Textures: sprite edges (session 15)

Everything 2D that is not a `DivCg` picture (windows, gauges, buttons, portrait frames, the battle interface,
fonts) is drawn as upright rectangles out of texture atlases, mostly through the `HyPrim` lists
(`HyPrimList_DrawSprite`, `HyPrimList_DrawTexVerts`, `HyPrimList_DrawTexVertsProj`). A rectangle's texture
coordinates end on a texel border inside the atlas. At 640x480 pixel centres are texel centres; above, the
outer half texel of the rectangle blends with the texel beyond its edge. What that texel is decides whether it
matters:

* the same picture going on, because the rectangle next to it on screen continues the texture from the same
  coordinate (slices of a frame), or because the atlas was packed with a row of each piece's surroundings (the
  portraits of the message window are packed pieces of one drawing): blending is right;
* nothing (transparent): the sprite's edge fades over half a texel instead of ending; harmless;
* another sprite, or unrelated texels across a hard step: a line along the edge (the lit segments of the
  stick LIPS window's gauge, the medal of the portrait frame, some glyph cells).

`sprite_clamp.cpp` handles the last case with geometry only. `finish_prim` (gx_vertex.cpp) offers it every
immediate primitive whose vertices are a direct f32 position, an optional RGBA8 colour and a direct f32
texture coordinate. For quads drawn with an orthographic projection that are upright rectangles on screen
(position matrix, projection and viewport are shadowed from the GX calls) with texture coordinates along the screen axes, sampled with the linear filter
through an identity texture-coordinate generator, each edge is examined: magnified (more than one render pixel
per texel), on a whole texel, inside the texture (or on the edge of a repeating one), not continued by a
rectangle drawn earlier in this frame or anywhere in the previous one (same texture, same texel scale,
coordinates that carry on), and "another picture beyond": the mean step from the edge row of texels to the row
beyond it is above 10 levels and above 2.5 times the step to the next row inside plus 10 (texels are read from
the game's memory in the GX formats I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8, CI4, CI8 with the palettes loaded,
colour times alpha). Such an edge is kept inside the sprite: the rectangle is drawn as up to 3x3 pieces, the
middle one with the original mapping, the pieces of the outer half texel with the texture coordinate of the
edge texel's centre. That is what a clamped texture of the sprite alone would give, and what 640x480 shows.
Positions at the corners are the original ones (the outline does not move), colours are interpolated.

Left alone: stitched picture tiles, primitives in display lists, indexed vertices, anything drawn with a
perspective projection (3D: effect cards and billboards, even when one faces the camera squarely; until session
16 such a quad was examined like a 2D one, though none was ever changed), rectangles that are rotated or mapped
with a second coordinate set, edges at a fraction of a texel (animated crops), and everything at 640x480
(`swv_gfx_stitch_enabled()`), or with `SWV_TILE_STITCH=0` or `SWV_SPRITE_CLAMP=0`.
`SWV_TRACE=gx` prints the counts every 120 frames (`sprite clamp, 120 frames: ...`), with a check of the
stitcher's side: primitives that sample one of `stitch.cpp`'s copies in a perspective projection, from a
display list or with indexed vertices (none expected; the first ones are logged as `stitched copy in a 3D
draw`).
`SWV_SPRITE_CLAMP_TEST=MIN,RATIO[,alt]` (dev) sets the two thresholds; with `alt` the code runs in every second
frame only, so the two frames of a `SIGUSR1` dump show the same scene with and without it.

### Textures: text edges (session 18)

All text the game draws as text goes through `GnuText` (`GnuTextBuf_DrawText`, decomp `text_800B8F94.c`) and one
font, `HyFont` (`src/Izumi/text_80363E1C.c`): glyph cells of 20x24 texels with 2-bit coverage, kept in two CI4
textures, the ASCII atlas (`HyFont_BuildAsciiTexture`, 512x128) and the glyph cache for everything else
(`HyFont_CreateCacheTexture`, square). Their palette (`gHyFontPalettes`, set 7) is white with an alpha ramp,
split by the game into two IA8 TLUTs; the text TEV samples the texture twice (map 0 with TLUT 0, map 1 with TLUT 1,
swap tables), and the coverage reaches the output through the alpha of the map-1 sample. A glyph is a 15x18 quad
at 640x480 (0.75 pixels per texel; 4.5 at 6x), one triangle strip per quad, in the order the outline style puts
them out (`lbl_803B9588`: none, one shadow copy, four or eight copies 2 pixels round the glyph, then the glyph).

Above 640x480 (and unless switched off: `text_edges=original`, `SWV_TEXT_EDGES=0`, deviation 11) the alpha of
the font textures gets a sharp edge:

* **Which textures.** `HyFont` registers the texel buffers of both textures with `swv_gfx_glyph_texture(data,
  bytes)` when it creates them (and with `bytes = 0` before it frees them; decomp `TARGET_PC`). `GXLoadTexObj`
  (`gx_texobj.cpp`) checks the data pointer of every load against them and tells aurora which texture maps hold
  a glyph texture: `GXSetTexAlphaEdges(mask, mode)`, an aurora command added by
  `cmake/patches/aurora-0005-text-alpha-edges.patch` (`GX_AURORA_SET_TEX_ALPHA_EDGES`). A load of any other
  texture clears that map's bit. The command is sent only when the mask or the mode changes (a few times per frame
  with text, never without).
* **The shader.** aurora copies the mask, restricted to the maps the TEV stages of the draw use, into the shader
  configuration (`ShaderConfig::texAlphaEdgeMask` / `texAlphaEdgeMode`, two former padding fields: every other
  configuration, and so every other shader and pipeline, is as before). For a flagged map, after the
  ordinary filtered sample, `a = clamp((a - 0.5) / |grad a| + 0.5, 0, 1)` with the screen-space gradient of the
  filtered alpha: the 0.5 crossing of the bilinear ramp becomes an edge one output pixel wide, wherever the ramp is.
  Colour channels are untouched, and an alpha that is flat (the TLUT-0 sample, whose alpha is 1, the inside of a
  glyph) stays what it was. Since session 21 the alpha and its gradient are computed from the four texels of the
  bilinear footprint (`textureSampleLevel` at their centres: the exact bilinear value and its derivative in texel
  space), and only the texture coordinate is differentiated in screen space (`dpdx` / `dpdy` of `uv * size`, at the
  top level of the shader). Until then the shader took `dpdxFine` / `dpdyFine` of the sampled alpha itself; that
  depends on how a backend runs helper invocations and fine derivatives of texture results, which could not be
  checked on Direct3D. The output on Vulkan is the same (6x and 3x crops of a subtitle and a message line: at most a
  few levels on edge pixels). It was not the cause of the broken text on Windows (below), only made robust while
  looking for it.
* **Outline copies.** With hard edges the eight copies of an outline no longer blur into one band: strokes are
  about 1.5 texels wide and the copies 2.67 texels apart, so the background shows between them in stripes. The
  game's text draw therefore marks its quads (decomp `TARGET_PC`, only while `swv_gfx_text_edges_active()`): it
  hands them to `HyPrim` in runs, outline copies (styles with two or more copies) and the rest, each run after a
  new list node 0x59 (`HyPrimList_AddTextEdge_PC`) that `HyPrimList_Draw` turns into
  `swv_gfx_text_outline(on)`. For outline copies the bridge sends mode 2, in which the shader takes the maximum of
  the alpha at eight points half a texel round the sample before the edge (the shape widened by half a texel),
  which closes the stripes. Vertices and draw order are the game's; a single shadow copy keeps mode 1. Half a
  texel was chosen on the 6x subtitle crops among 0, 0.5, 0.6, 0.75 (0: stripes; above 0.5: heavier outline).
* **Solid outline** (setting value 2, `swv_gfx_text_outline_solid()`, non-zero only while text edges are active).
  Nothing changes in the bridge or the shader: the game's text draw (decomp `GnuTextBuf_DrawText`, `TARGET_PC`)
  asks it per glyph with an outline style of two or more copies and then (a) gives the copies the full alpha
  (times the glyph's fade) and (b) for the eight-copy style puts out sixteen copies at 22.5° steps on a circle of
  radius `glyph->f14` instead of the 3x3 grid. The copies are still marked as outline copies, so mode 2 (widened
  by half a texel) closes the ring to the glyph. Both callers that size the vertex buffer from the text's quad
  count (`GnuTextBuf_Draw`, `GnuTextParts_Draw`) double it while the setting is on.
* **Scope checks.** `SWV_DUMP_PRIMS` prints `[gx] text edges: maps M mode N` at every change; replaying a dump
  with the TEV orders of each draw shows which loaded textures were drawn with the treatment (`docs/bringup.md`,
  "Session 18 — font": only the 512x128 CI4 font texture). At 640x480 no command is ever sent and the list nodes
  are not made.
* `SWV_TEXT_EDGES=point` (dev) draws the flagged maps with point sampling instead, for comparisons (mode 3).
* **Start-up check** (session 21, `platform/gfx/src/text_test.cpp`). Inside the game's first `GXInit` the bridge
  draws a test card into an offscreen target (`GXCreateFrameBuffer`), with draws blocking until their pipelines
  are compiled: a 32x32 CI4 texture with an IA8 palette of the font's four alpha levels (a ring, strokes 1.5 texels
  wide like the font's, a diagonal, a dot), magnified 4.5x and 1.5x, once in mode 0, 1 and 2, grey = alpha. It is
  read back with `AuroraReadbackCaptureColor` a few frames later and compared: where the mode-0 alpha is above 0.75
  the mode-1 copy must be above 0.75, where it is below 0.25 the copy must be below 0.25, the mode-2 copy must cover
  the inside; at most 2 % may disagree, and the sharp copy must have fewer soft pixels than the filtered one.
  Pass: `text edges: start-up check passed (...)`. Anything else (wrong pixels, a card that did not render, no
  readback) logs `FAILED` and `text_edges_mode()` returns 0 for the run. While the result is pending (the logos)
  text is drawn as Original too. A second `GXInit` follows, so the game starts from the GXInit state as before.
  `--text-test PNG` / `SWV_TEXT_TEST=PNG` writes the card, `SWV_TEXT_TEST=off` skips the check.
* **Palette guard** (session 21). A glyph texture gets the treatment only if the IA8 palette in its TLUT slot
  reaches alpha 0xC0; otherwise the edge at 0.5 would make the text vanish (log line `the font palette in TLUT N
  reaches alpha 0x.. only: drawn as Original`). This is what the first run on real Windows showed: see below.
* **The Windows text bug (session 21).** On Windows the game's text was faint with Original and broken into
  fragments with Sharp. Cause: decomp `HyPaletteUnit_SetColors` converts the PS2 alpha (0x80 = opaque) with
  `(s8)(255 * a / 128)`; for 128..255 a float -> `s8` conversion is undefined in C. The Wii (fctiwz + stb) keeps the
  low byte; the Linux build does the same (scalar `cvttss2si`); the Windows build (clang-cl) vectorised the loop with
  `packssdw` / `packsswb`, which saturate: the font's alpha ramp stopped at 0x7F, so the text had half its alpha
  (faint) and its filtered alpha hardly crossed 0.5 (Sharp: only fragments). Fixed in the decomp (`TARGET_PC`:
  `(u8)(s32)(...)`). Found under Wine with the Windows build on Vulkan (it is not Direct3D-specific): the TLUT dump
  (`SWV_DUMP_PRIMS`) showed `... 75ff 7fff 7fff ...` against `... 75ff 87ff 97ff ... ffff` on Linux. A scan of the
  Windows game objects for vectorised float -> 8/16-bit conversions (`cvttps2dq` followed by `packss*` /
  `packus*`) found these others, all exact for values in range (colours 0..255, sticks): `MrsPalette_Apply`,
  `IzGxSetCopyClear`, `IzGlare_DrawQuad`, `IzGlare_DrawTexQuad`, `IzGxSetMatColor` (u8 colours from 0..1 floats:
  saturate instead of wrapping only outside 0..255), `IzPadServer_MapSticks` / `CheckDevice` (s16), `HyLoadLights`,
  `IzTexConv_ConvertClut` / `ConvertImage` (masked, exact).
* **Shader dumps (dev).** `AURORA_DUMP_WGSL=DIR` writes every generated shader (`gx_HASH.wgsl`, text-edge shaders
  `gx_HASH_edgesN.wgsl`; aurora-0005). Dawn's `tint` translates them offline: configure Dawn's source tree
  (`build-*/_deps/dawn-src`) in a scratch directory with `-DTINT_BUILD_CMD_TOOLS=ON -DTINT_BUILD_HLSL_WRITER=ON
  -DTINT_BUILD_SPV_WRITER=ON -DDAWN_ENABLE_VULKAN=OFF -DDAWN_USE_GLFW=OFF -DDAWN_FETCH_DEPENDENCIES=OFF
  -DTINT_BUILD_TESTS=OFF -DDAWN_BUILD_SAMPLES=OFF` and build the target `tint` (about 760 steps); then
  `tint --format hlsl-fxc|hlsl|spirv -ep fs_main FILE.wgsl` shows what Direct3D (FXC, DXC) and Vulkan get. All text
  shaders of the game pass all three.

Candidates that were compared (session 18): point sampling (blocky texel squares), a one-time 4x upscale of the
glyph textures (bicubic, edge squeezed; modelled offline: the same shapes as the shader edge, but needs replacement
textures that follow the glyph cache, and still a soft edge of about one pixel at 4.5x), a bicubic reconstruction
of the alpha before the edge (16 taps; curves very slightly rounder, otherwise the same as bilinear on the crops),
and the bilinear edge, which was taken.

### The PS2 frame alpha and the glare of mode 0 ("Lighting: Corrected")

Why: `docs/deviations/README.md` entry 14. The game's glare filter (`IzGlare_Draw`, decomp `text_803866D0.c`) has a
mode 0 that takes as glow sources the pixels whose frame alpha is below a threshold. The frame alpha is the PS2's:
each draw writes its source alpha there, or at least 0x80 if it has the GS's FBA bit set (attribute bit 22 in this
program, `fn_8039D3AC`), and the frame is cleared to 0x80. The Wii version returns from mode 0 at once.

How, from the game's side to aurora:
- `HyEnv_AddGlareFilterEntry` calls `swv_gfx_ps2_glare_request()` for a glare of mode 0. The bridge honours every
  request, only with "Lighting: Corrected" (with `SWV_PS2_GLARE=menu`, development: only while a scene that was
  compared with the PS2 allows it, `swv_gfx_ps2_glare_allow`, from `SysMainMenu_ctor` / `_dtor`). From the request on, it
  turns on aurora's `GX_AURORA_SET_PS2_FRAME_ALPHA` (`aurora-0008-ps2-frame-alpha.patch`). When a frame goes by
  without a request, it turns it off again at the next call.
- `fn_8039D3AC` (the render state's copy of attribute bit 22) calls `swv_gfx_ps2_fba(bit)`, and
  `HyEnv_RenderEntries` sets FBA before and after its entries. The bridge passes changes to aurora while the
  frame alpha is on.
- In aurora, while it is on, every draw that writes colour also writes alpha, without blending. The pipeline
  config's `dstAlpha` is 255 for FBA (aurora's own destination-alpha path, blend constant), or `PS2DstAlphaSource`
  for "the source alpha": alpha blend component One / Zero. The colour blend factors stay those of the real
  (RGB8) format, so the colours are unchanged. Clears that clear colour also clear alpha.
- `IzGlare_CaptureEfb` calls `swv_gfx_ps2_copy_alpha()` before its `GXCopyTex`. That one copy is made as from an
  EFB with alpha (`copy_tex` swaps the pixel format for the call). Every other copy keeps the opaque alpha of an
  RGB8 EFB.
- `IzGlare_Draw` runs mode 0 when `swv_gfx_ps2_glare_active()`. It then uses the PS2's factors (deviation 14).
- aurora keeps this state in `lib/gx/ps2_frame_alpha.hpp`, not in `gx.hpp`. That header is part of the pipeline
  stamp, and the layout of the pipeline configuration does not change, so the shipped list stays valid. The
  configurations the glowing menu adds (alpha written) were merged into `pso_list.txt` from menu runs at 1x and
  2x (`tools/pso_list.py collect ... --merge`).

With the frame alpha off (any frame without such a request, and "Wii original"), aurora gets no new command and
draws as before: the same pipelines, the same output. The alpha channel of the EFB colour target is otherwise
unused with RGB8: copies force it opaque, `DSTALPHA` blend factors are mapped to ONE / ZERO, and nothing presents
it. Recording into it therefore changes no colour. `SWV_TRACE=gx` logs the FBA calls every 60 frames
(`ps2 glare: frame N, fba 0: ...`).

### Textures: 3D models and maps (session 16)

The game sets up every texture of its 3D scenes (battle units and fields, free-movement maps, event models,
effects) in `HyTev_SetupTexture` (decomp `text_803926FC.c`): `GXInitTexObj` / `GXInitTexObjCI` without mipmaps,
then `GXInitTexObjLOD(min, mag, 0, 0, 0, bias clamp on, edge LOD on, GX_ANISO_1)` with the linear filter (the
nearest filter only when the material asks for it, `HySetTexFilter(0)`), and the wrap mode from the material's
PS2 `CLAMP` word (`HySetTexWrap`: repeat or clamp per axis). The textures carry no mip levels on the disc. So
there is nothing for LOD, mipmap or anisotropy handling to get wrong: the bridge passes the fields through
(`rebuild` in gx_texobj.cpp, Wii register layout), and aurora's sampler (`TextureBind::get_descriptor`) becomes
linear min / mag, no mipmap filter, LOD clamped to 0, anisotropy 1, clamp-to-edge or repeat. Above 640x480 a
3D texture is simply sampled at more points: less minification (less shimmer than at 640x480), more
magnification (bilinear), the same as Dolphin at the same internal resolution. Seen in 215 dumped frames of
sequences 1020, 1030, 1082 and battle 2008 at 6x (29190 3D draws): only these sampler states occur. Compared
with Dolphin at 6x (`docs/bringup.md`, "Session 16 — seam3"): the same picture to within one level.

**`emulateXfb` must be true.** With `emulateXfb = false` aurora presents the EFB at `aurora_end_frame` and
ignores `GXCopyDisp`. `IzFrame_End` does `GXCopyDisp(xfb, 0)` and then `IzGxCopyEfbToTexture`, a full-EFB
`GXCopyTex` *with clear*, so the presented EFB would be the cleared one (black). gfx_test reproduces this
sequence; with `emulateXfb = true` the XFB copy is presented.

### VI and frame pacing

* Retrace counter = `floor((now - t0) / (1001/60000 s))` from a steady clock started by `swv_gfx_init`.
  `VIGetRetraceCount` returns it; `swv_gfx_set_retrace_rate(hz)` changes the rate (0 = unlimited).
* `VIWaitForRetrace`: `swv_sched_leave()` → if a frame is pending (`VISetNextFrameBuffer`/`VIFlush` since the
  last present) and this is the GX thread: `swv_frame_present()` → sleep until the counter passes its value
  at entry → `swv_sched_enter()` → on AURORA_EXIT call the exit callback (or `exit(0)`) → run the pre/post
  retrace callbacks once per elapsed tick (at most 4), each under `swv_irq_disable`. This is exactly the
  hardware contract, so `IzVIWaitRetraceCount(last + interval)` and the game's 30/60 fps logic work unchanged;
  the 100-wait warm-up in `IzVideo_Init` presents once and then only waits.
* `swv_frame_present()` (platform.h contract): close a pending primitive, black-out if `VISetBlack(TRUE)`
  (aurora `GXClear` + `GXCopyDisp` into the XFB), destroy retired texture objects, `aurora_end_frame`,
  `aurora_update` (events), hold while paused (focus loss with `pauseOnFocusLost`), `aurora_begin_frame`
  (retried while minimised). Only the GX thread presents.
* `VIGetTvFormat` = 0 (NTSC), `VIGetScanMode` = 2, `VIConfigure` → aurora (sets the EFB size),
  `VIGetNextField`, `VIGetDTVStatus`, `VIGet{Next,Current}FrameBuffer`, `VISetPre/PostRetraceCallback`.
* Measured: 59.97 fps over 600 frames (605 retraces including the first frames' pipeline compiles); vsync off.

Why present inside `swv_sched_leave`: `aurora_end_frame` waits for the GX worker and the GPU; other Wii
threads (loader, batch) can run meanwhile. This is safe only because no other thread writes GX FIFO commands
(Wii games keep GX on one thread; `GXInitTexObj*` from the loader touch only the side table). If one ever does,
move the present before `swv_sched_leave`.

### Input

* `KPADRead`/`KPADReadEx` as above; `KPADReadEx`'s error: 0 with data, −2 (`NO_CONTROLLER`) if `WPADProbe`
  says so, else −1 (`NO_DATA`). `KPADSetControlDpdCallback` stores the callback; `KPADEnable/DisableDPD` call
  it with `KPAD_STATE_CTRL_DPD_FINISHED` (the game's is empty). `KPADEnable/DisableStickCrossClamp`: flags.
  `WPADRegisterBLCWorkarea`: no-op. `WENCGetEncodeData`: silence. `WUD*`: stubs. Everything else → aurora.
* What the game uses (`IzPadServer_MapButtons`, `text_8037F9D0.c`): all three layouts. Wii Remote alone and
  with Nunchuk (Z 0x2000, C 0x4000), and the **Classic Controller** fully (16 buttons + both sticks). The IR
  pointer is off except in contexts that enable it (`IzKPadSetDPD`); accelerometer data is copied but not
  used for gestures (D's inference). Rumble: `WPADControlMotor` → aurora (SDL rumble).
* Device policy (channel 0): always **Wii Remote + Nunchuk**; keyboard, mouse and an SDL gamepad feed it at
  the same time (aurora: arrows = D-pad, Space = A, WASD = stick, LShift = Z, E = C, Enter = +, Tab = −,
  Backspace = HOME, 1/2; the bridge adds X = B, which aurora binds only to the right mouse button; gamepad
  bindings and `cmake/patches/aurora-0004-gamepad-b-on-east.patch` in `docs/controls.md`). The first version
  reported a Classic Controller whenever a gamepad was connected; that disabled keyboard and mouse, because the
  game's classic mapping reads only the classic buttons. `SWV_WPAD_DEVICE=core|nunchuk|classic` forces a
  device (`classic`: aurora's gamepad bindings cover the whole classic layout; not tested). The gamepad path
  was first verified with a virtual Xbox 360 pad (`/dev/uinput`; `bringup.md`, Session 8 — inp) and has since
  been used by hand with an Xbox controller (sessions 13 and 19).

### MTX

`PSMTX*`, `PSVEC*`, `PSQUAT*` and the game's `C_MTX*` names are one-line wrappers over aurora's C versions;
`C_MTX44Inverse` (Gauss-Jordan with partial pivoting) and `PSMTX44Scale` / `PSMTX44Identity` / `Concat` /
`Copy` are implemented (aurora declares but does not define them).

### TPL

`TPLBind` byte-swaps the palette header, descriptor table, image headers (u16 height/width, u32 format,
offset, wrap, filters, f32 LOD bias) and CLUT headers in place, turns offsets into pointers (SDK `unpacked`
flags honoured) and leaves texel and palette data big-endian. It is idempotent (a bound palette has its
version in host order; the SDK's would add the base twice). `TPLGet(pal, id)` returns
`&descriptors[id % n]`. `TPLGetGXTexObjFromPalette` initialises a game `GXTexObj` (CI formats with
`GX_TLUT0`). Verified on `strapA_ENG.tpl` (C8 + RGB565), `Loading_00.tpl` (C8 + RGB5A3),
`WC_DVD_RETRY_ENG.tpl` (C4 + RGB565).

## Byte order

aurora's GX on x86 reads GX command and texture memory as the hardware would (big-endian), except vertex
arrays, whose endianness is a parameter.

| Data | Where it comes from | What aurora expects | State |
|---|---|---|---|
| Pipe writes (`0xCC008000`) | game values, numeric | host values; aurora's FIFO stores them big-endian | **ok**: the bridge keeps them as GX bytes and replays them |
| u8 pipe stores of shifted colours (`color`, `color>>8`, ... in `text_803926FC.c`) | numeric `u32` in the game's vertex structs | bytes | ok as long as `color` has the Wii's numeric value (A's swap rules keep values numeric) |
| u32 pipe store of a colour **loaded from memory** (`col[idx]`, `fn_8038BBFC`) | colour array bytes | the bytes in memory order (the Wii's BE load + BE store kept them) | rewritten as `SWV_WGP_U32_MEM` (byte-reverses the LE load) |
| Vertex arrays (positions, normals, texcoords: f32, stride 16/8) | built/copied by the CPU with native stores | per array: `le` flag | passed with `le = true` |
| Colour arrays (`GX_VA_CLR0`, RGBA8, stride 4) | vertex colour data of the same kind as the u32 pipe store above reads | aurora's `fetch_rgba8` reads **bytes** whatever `le` says | consistent with the pipe path; **verify** on the first model render that the bytes are R,G,B,A (they come from model data through `IzStdMemcpy`, unchanged since the PS2) |
| Index data | pipe writes (`IzMesh_Emit*Index16`) | big-endian in the FIFO | ok |
| Display lists | built at run time by aurora's `GXBeginDisplayList` (no list on disc) | aurora's own encoding | ok (opaque to the game; trailer added by the bridge) |
| TPL texels and TLUTs | disc, big-endian | big-endian | ok, left as is by `TPLBind` |
| TPL headers | disc, big-endian | — (read by the game) | swapped in place by `TPLBind` |
| HTX C8 / C4 texels, 32-bit CLUT (split into two IA8 TLUTs) | game converter, byte stores | bytes | **ok**: every HTX on the disc is C8 with a 32-bit CLUT (PVRT 0x6c09 ×112 files, 0x6409/0x6408 ×11) |
| HTX RGBA8 texels | converter: `IzTexConv_PutRGBA8` loads the PS2 word natively and stores natively | GX RGBA8 tile bytes A,R…G,B | **wrong on PC** (R/B swapped, alpha from R): needs the patch below. Verified both ways in gfx_test |
| HTX RGB5A3 texels, 16-bit CLUT entries | `IzTexConv_PutRGB5A3`, `IzTexConv_ConvertClut` native u16 stores | big-endian u16 | **wrong on PC**: needs the patch below |
| Movie frames (CRI) | `platform/cri` writes GX RGBA8 tile bytes | bytes | ok (and invalidation, see above) |
| EFB copies | GPU-side in aurora | — | ok |

**Converter fix** (`text_80398158.c`; proposed here, since applied in the decomp under `TARGET_PC`, so
`gfx_test`, which links the decomp's converter, shows the fixed result):

```c
/* IzTexConv_PutRGB5A3 */
#ifdef TARGET_PC
    arg0[arg1] = __builtin_bswap16(out); /* PC: GX texels are big-endian */
#else
    arg0[arg1] = out;
#endif
/* IzTexConv_PutRGBA8 */
#ifdef TARGET_PC
    c = __builtin_bswap32(arg2[arg3]);   /* the Wii read the PS2 bytes R,G,B,A as a big-endian word */
#else
    c = arg2[arg3];
#endif
    ...
#ifdef TARGET_PC
    arg0[arg1] = __builtin_bswap32(v);
#else
    arg0[arg1] = v;
#endif
/* IzTexConv_ConvertClut, 16-bit branch */
#ifdef TARGET_PC
        *dest = __builtin_bswap16(out);  /* PC: TLUT entries are big-endian */
#else
        *dest = out;
#endif
```

Two observations about the 16-bit path (present in the original game, the decomp matches): the tiling loop
(`text_80398158.c:825`) indexes `u16` texels with a 32-entry tile stride (`<< 5`), so it writes twice the
image size and leaves gaps; and `IzTexInfo_InitFromPs2`/`IzTexInfo_SetGxFormat` label 16-bit output GX format
4 (RGB565) although the texels are RGB5A3. No HTX on the disc takes this path (PVRT `0x60EE`/low byte 8 RGB),
so it is probably dead; if model textures use it, it renders garbage on the Wii too.

## Decomp edits (branch `pc-port`; committed since)

* New `include/revolution/gx_wgpipe.h` (TARGET_PC only): `swv_wgp_u8/u16/u32/f32` declarations (C linkage)
  and the `SWV_WGP_U8/S8/U16/S16/U32/F32/U32_MEM` macros.
* The 10 files with pipe stores (`homebutton.cpp`, `text_80019544.c`, `text_800E0908.cpp`, `text_800E1BD0.c`,
  `text_803866D0.c`, `text_80388D7C.c`, `text_803926FC.c`, `text_80399D0C.c`, `text_8039F0B8.c`,
  `text_803AA360.c`): every run of store lines (runs merged across ≤ 3 other lines) became
  `#ifdef TARGET_PC <rewritten lines> #else <original lines> #endif` (15 blocks, 214 stores), plus
  `#ifdef TARGET_PC #include "revolution/gx_wgpipe.h" #endif` after `#include "common.h"` (one guarded include
  per file: the macros need a declaration, and `pc_compat.h`/`common.h` belong to A). Done by
  `tools/gfx_test/wgpipe_rewrite.py --apply` (idempotent).
* Matching build after the edits: `ninja` → `build/SAKENS/main.dol` SHA-1
  `bcac2ab28662d7cb7460a520d5e90cf8e5d4aa60` (OK). PC compile of the 10 TUs with the `build/` flags (and
  `pc_xform.py --cxx` for `text_803AA360.c`): 0 errors.

## Contract additions (platform.h is unchanged)

| Who | What |
|---|---|
| G (boot) | `aurora_initialize` with `emulateXfb = true`, `vsync = false`, `gxProcessingMode = GX_PROCESSING_THREAD`, `mem1Size = mem2Size = 0`; then `swv_gfx_init()` on the main thread before the game's first GX call (opens the first frame, records the GX thread, starts the VI clock); optionally `swv_gfx_set_exit_callback()` → the game's power callback. Link `swv_gfx`, never `aurora::*` |
| E (OS) | call `swv_gfx_invalidate_range(addr, len)` from `DCFlushRange`, `DCFlushRangeNoSync`, `DCStoreRange` (cheap). Provide `swv_sched_leave/enter`, `swv_irq_disable/restore` (used by `VIWaitForRetrace` and the retrace callback setters). VI, KPAD/WPAD and TPL are in `swv_gfx`, not `platform/rvl` (platform_spec §10 listed some of them under E) |
| everyone | platform code that calls aurora's SDK functions directly must `#include "swv_aurora_names.h"` first (generated in `<build>/platform/gfx/aurora_renamed/`) |

## Tests

```sh
cmake -S tools/gfx_test -B build-gfx32 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/toolchain-i686-linux.cmake \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
ninja -C build-gfx32                      # ~20 s; reuses build-aurora32 (Dawn is not rebuilt)
build-gfx32/gfx_test --disc ../SakuraWarsVWii/DATA/files/DISK1 --frames 600 --shot 120:/tmp/a.png
build-gfx32/gfx_test --synthetic --shot 120:docs/img/gfx_test_synthetic.png    # no game art
build-gfx32/gfx_test --null               # Dawn Null backend
python3 tools/gfx_test/sdk_abi_check.py build build-gfx32   # game call sites vs bridge ABI (~5 s)
```

gfx_test is compiled like game code on its "game side" (`game_side.c` sees only `game_sdk.h`, Wii-ABI
prototypes, and `revolution/gx_wgpipe.h`) and links the decomp's `text_80398158.c` + `text_80399ADC.c` with
the game's flags; `stubs.c` provides the scheduler/IRQ contract and the few game helpers the converter uses.
It also runs clean under AddressSanitizer (i686).

## Open problems

State as of 2026-11-27: 1 and 2 are fixed in the decomp (`sdk_abi_check.py build-g build-g`: 0 mismatched
calls); 5: the top-level build is the normal build now, and the Windows build (clang-cl, `docs/windows_build.md`)
links and runs under Wine and on one real Windows PC; of 4, models, fog, lighting, fades, retrace callbacks, the
exit path and the gamepad mapping (a virtual pad, later an Xbox controller by hand: `bringup.md`, sessions 13 and
19) have been seen working in the game, while rumble and the classic mapping remain untested. 3 and 6 stand.

1. **Call sites that need decomp fixes** (`sdk_abi_check.py`; the bridge has the SDK signature, the game
   passes something else; not F's lines, so left for A2):
   * colour passed by pointer instead of by value: `GXSetCopyClear(&packed, …)` in `WdcError_Check`
     (`text_80019544.c`); `GXSetTevColor(…, &c)` in `GnkHbm_DrawIcon` (`homebutton.cpp`), `fn_803941C8` and
     `HyTev_SetupMaterial` (`text_803926FC.c`); `GXSetTevKColor(k, &c)` ×3 in `IzFrame_Begin`
     (`text_8039AA1C.c`); `GXInitLightColor(light, &copy)` ×4 in `HyLoadLights` (`text_80388D7C.c`).
   * `GXInitTexObjLOD(obj, minF, magF, 0, (f32)minLOD, (f32)maxLOD, bias, edge, 0)` with prototype
     `(void*, s32, s32, s32, f32, f32, f32, u8, s32)` in `WdcError_InitTexObj` (`text_80019544.c`) and
     `SysStrap_InitTexObj` (`text_800E0908.cpp`): on the Wii this meant minLod = minLOD, maxLod = maxLOD,
     bias = bias, biasClamp = 0, edgeLod = edge, aniso = 0; on i386 it must be called that way.
2. **HTX converter byte order** for RGBA8/RGB5A3/16-bit CLUTs (patch above; A2).
3. Vertex-format state set *inside* a display list is not reflected in the bridge's VCD/VAT shadow after
   `GXCallDisplayList`. Harmless for the game (it sets the format before every immediate draw); would
   mis-size a following `GXBegin` that relies on the list's format.
4. Not verified yet, need the real game: colour-array byte order of models, `GX_CTF_A8` copies, fog,
   lighting, `VISetBlack`, retrace callbacks, pause/minimise, the exit path, gamepad/classic mapping, rumble.
5. The production link (top-level build with aurora targets) was configured and generated but not built
   (Dawn would be rebuilt; disk is short). The Windows asm-label prefix (`_` on i686 MinGW) is handled by
   `__USER_LABEL_PREFIX__` but untested; MSVC proper has no asm labels (clang-cl/MinGW only).
6. Each re-initialised stack `GXTexObj` (e.g. `WdcError_Draw` every frame) gets a new aurora object id, so
   aurora re-hashes its texels on first use each frame. Cheap for the sizes involved; cache by content if a
   profile ever shows it.

## Host UI and run-time settings (session 13)

For the PC settings screen (`docs/options.md`; API in `swv/gfx.h`):

- `swv_gfx_set_ui_callback(fn)`: `fn` runs on the GX thread before each `aurora_end_frame`, with aurora's Dear
  ImGui frame open. While it returns non-zero, `swv_frame_present` keeps presenting the game's last picture
  (aurora's XFB) with the UI on top and does not return to the game; the present hook still runs per pass, the
  VI clock is moved on by the time held, and the frame buffer is not resized while held.
- `swv_gfx_set_render_scale`, `swv_gfx_set_lighting` (old name `swv_gfx_set_soft_additive`), `swv_gfx_set_text_edges`:
  what `SWV_RENDER_SCALE` / `SWV_LIGHTING` / `SWV_TEXT_EDGES` set, changeable at run time.
- `swv_input_poll`, `swv_input_last_hold`, `swv_input_suppress_until_release`: the emulated remote for the UI
  while the game does not read it, and "no buttons for the game until all are released" after the UI closes
  (also used for Alt+Enter, whose Enter is the game's Plus).
- A `window resized` log line with the window, frame-buffer and render sizes.


## Pipelines and caches (session 22)

aurora turns every distinct combination of GX state a draw uses (TEV stages, colour channels, texgens, vertex
formats, blend / depth / fog / alpha-compare modes: `gx::PipelineConfig`, 2772 bytes; `clear::PipelineConfig` for
EFB clears) into a WebGPU render pipeline: a WGSL shader generated from the configuration, translated by Dawn's
Tint to SPIR-V (Vulkan) or HLSL (Direct3D), then compiled by the driver (Vulkan) or by Microsoft's HLSL compiler
(Direct3D). Before this session it did that on **one** worker thread and **skipped** every draw whose pipeline was
not compiled yet (`gfx::get_pipeline` fails at encode time; `AuroraSetDrawsBlocking(true)` was the only way to
wait, used by the start-up text check). A new scene therefore showed black or partly drawn frames until its
pipelines were compiled. Measured with empty caches (no per-user cache, no Dawn cache, no Mesa cache), the opening
of battle 2001 (45 new pipelines at its first 3D frame) on Vulkan / RADV: frames 2191-2240 (0.8 s) partly drawn
(the sky, the water and the statue missing, the fade-in gone), 1363 draws skipped up to frame 2400; the same under
Wine with the Windows build. On Direct3D 12 the compile is FXC (below), much slower per pipeline: the
"black for a few seconds" reported from a Windows PC on the first battle.

### What the port does (aurora-0006-pipeline-wait-stats.patch, `platform/gfx/src/pso.cpp`)

1. **Draws wait instead of being skipped**, within a budget per frame (`SWV_PSO_WAIT`, default 1000 ms; 0 = the
   old behaviour). A draw whose pipeline is not ready is recorded as usual and its pipeline is noted; when the
   render pass is handed to the render worker (`enqueue_pass`), the recording thread waits until every noted
   pipeline of that pass is compiled or the frame's budget is used up. Waiting per pass, not per draw, lets all
   pipelines of a scene compile at the same time on several threads. A pipeline still missing at the end of the
   budget is skipped as before (and logged).
2. **Several compile threads** (`SWV_PSO_THREADS`, default half the processors, 1..4; aurora had one).
   Dawn's pipeline creation is designed to run concurrently (its own `CreateRenderPipelineAsync` initialises
   pipelines on worker threads). Battle 2001's first frame: 31 + 14 pipelines in 162 + 72 ms with 4 threads,
   465 + 214 ms when the same waits were made draw by draw on one queue.
3. **A pre-warm list shipped with the game**: `platform/gfx/pso_list.txt` (text, committed) becomes
   `initial_pipeline_cache.db` next to the program (the build makes it in the build directory; `installer/package.py`
   puts it in `payload/runtime/`, which `swv-install` copies next to the program). aurora merges it into the
   per-user cache at start and compiles every known configuration in the background from the first frame, in the
   order the game first used them (frame of first use in the coverage runs), so the title, the menus and the
   first battle come first. Draws that need a pipeline go ahead of the warm-up queue.

What it costs: the warm-up runs on the compile threads while the logos and the title play. Measured on Linux /
Vulkan (16 threads, empty caches): the shipped list (688 configurations) is compiled in 1.7 s (6.0 s of compile
time on 4 threads), before the second frame; time to frame 120 4.28 s with the list against 4.32 s without (three
runs each), 59.9 fps from frame 600 to 1200 in both; the same under Wine. With the list, battle 2001 from empty
caches waits 0 ms and skips no draw (Linux and Wine, every frame of the first 5 s of the scene saved: the
fade-in rises without a drop). On a slower machine with FXC the warm-up takes longer; draws that need a pipeline
still compiling go ahead of the remaining warm-up. The per-frame wait can be a hitch of up to the budget when a scene needs
pipelines that are neither in the list nor in the per-user cache.

### The caches

| File | Where | What | Clear it by |
|---|---|---|---|
| `pipeline_cache.db` | the `cache` sub-folder of the per-user folder (aurora's `cachePath`, set by `src/main/main.cpp`): Windows `%APPDATA%\SakuraWarsV\cache`, Linux `$XDG_DATA_HOME/SakuraWarsV/cache` (default `~/.local/share/SakuraWarsV/cache`); before session 24 `.../Sakura Wars V` (`SDL_GetPrefPath`) | the pipeline configurations this computer has used (aurora); compiled in the background at every start | deleting the file (with `-wal` / `-shm`) |
| `dawn_cache.db` (Vulkan), `dawn_cache_d3d12.db`, `dawn_cache_d3d11.db` | same folder | Dawn's compiled shaders (Direct3D: the compiled HLSL; Vulkan: the driver's pipeline cache data), keyed by the shader text and compiler options, the backend, the adapter and its driver. One file per backend since session 23 (aurora-0007): aurora deletes every row a run did not use once its warm-up is done, so with one shared file each switch of the graphics backend threw away the other backend's compiled shaders | deleting the file |
| `initial_pipeline_cache.db` | next to the program (read only) | the shipped pre-warm list | not needed: rebuilt / reinstalled with the game |
| the driver's cache | Mesa: `~/.cache/mesa_shader_cache*`; NVIDIA / AMD on Windows: their own | compiled GPU code | the driver's documentation |

On a second run the configurations come from `pipeline_cache.db` and the compiled code from `dawn_cache.db`, so
the warm-up is fast and nothing waits. The per-user cache is tied to the build's **pipeline stamp**
(`gx13-<hash>`, below): when a new build has another stamp, aurora empties `pipeline_cache.db` once (log line
`Pipeline cache was written by a build with other pipeline configurations ... emptied`); a cache from before
stamps existed is kept.

**Per backend** (session 23, "Graphics backend" in [options.md](options.md)): `pipeline_cache.db` and the shipped
list hold GX configurations, which do not depend on the backend (the same rows under Linux / Vulkan and Windows;
what differs per device, such as dual-source blending, is decided when a configuration is compiled), so the
pre-warm works the same after a switch of backend. Dawn's keys contain the backend, the adapter, the driver
version and the device toggles, so a blob of one backend or driver is never used for another (a driver update
simply misses and recompiles); each backend has its own `dawn_cache*.db` so that a switch does not prune the
other's. A start that tries a backend and falls back (`Vulkan unavailable ..., using Direct3D 12`) opens the file
of the backend that is used. Before session 23 the Windows build used `dawn_cache.db` for Direct3D 12: on the
first start with Vulkan those rows are pruned once from that file, and Direct3D 12 starts a new
`dawn_cache_d3d12.db`.

### The pipeline stamp and the list's validity

The configuration structs are raw bytes; their layout belongs to one aurora version and patch set.
`cmake/aurora.cmake` hashes the (patched) headers that define them (`lib/gx/pipeline.hpp`, `lib/gx/gx.hpp`,
`lib/gfx/clear.hpp`) with aurora's `GXPipelineConfigVersion` into the stamp, writes it to `<build>/pso_stamp.txt`
and compiles it into the game (`SWV_PSO_STAMP`, `AuroraSetPipelineCacheStamp`). The list carries the stamp it was
made with; aurora uses a bundled list only when its `swv_stamp` table holds the build's stamp (else
`Bundled pipeline cache ... is for other pipeline configurations ...: not used`), the build makes no `.db` from a
stale list (warning), and `installer/package.py` refuses to package one (`--no-pso-list` ships none). aurora itself
also drops rows of an older `GXPipelineConfigVersion` and rows of the wrong size. A change to the shader generator
alone (same structs) keeps the list valid: every configuration is still a valid input, only the generated shader
differs. The Windows and the Linux build have the same stamp and produce byte-identical rows (battle 2001 under
Wine and on Linux: 89 rows, the same hashes and bytes), so one list serves both.

The list holds render state only: per row the type, the config version, the frame of first use, aurora's hash and
the struct as differences from a reference row (`base` line). `tools/pso_list.py check` prints its sizes and the
longest run of printable bytes (0 in the shipped list); `package.py` checks the `.db` the same way (only aurora's
three tables, every row a configuration of the expected size starting with its version, no run of 8 printable
bytes). No texture, vertex or other game data and no compiled shader is in it. Regenerating it: `docs/release.md`,
"Pipeline pre-warm list".

### Direct3D 12: what compiles the shaders (from Dawn's code)

Direct3D 12 ran the game on one Windows PC (NVIDIA) before this session's changes; what follows was read from
Dawn's code and not measured there. Since session 23 Vulkan is the Windows default and Direct3D 12 is used only
when Vulkan cannot start or when chosen (`docs/options.md`, "Graphics backend"), so this matters less now.


* The release build has `DAWN_USE_BUILT_DXC=OFF` (`build-release-windows/CMakeCache.txt`), so Dawn force-disables
  the `use_dxc` toggle (`PhysicalDeviceD3D12.cpp`, `SetupBackendAdapterToggles`) although aurora asks for it:
  shaders are compiled with **FXC**, `D3DCompile` from `d3dcompiler_47.dll`, which is part of Windows
  (`d3d/PlatformFunctions.cpp`). Nothing has to be shipped for that.
* Flags (`RenderPipelineD3D12.cpp`): FXC with `D3DCOMPILE_OPTIMIZATION_LEVEL0` (the `fxc_optimizations` toggle is
  off by default), `D3DCOMPILE_IEEE_STRICTNESS` unless `d3d_disable_ieee_strictness`, row-major matrices; one
  vertex and one fragment compile per pipeline, in `RenderPipeline::InitializeImpl`, on the thread that calls
  `CreateRenderPipeline` (aurora's compile threads). Optimisation is already at its lowest level; the remaining
  toggle, `d3d_skip_shader_optimizations` (`D3DCOMPILE_SKIP_OPTIMIZATION`), was not added: unmeasured gain, and
  it changes the generated code on a path that has not been re-run since.
* The result is stored in Dawn's blob cache (`DAWN_TRY_LOAD_OR_RUN` in `ShaderModuleD3D12.cpp`; since session
  23 `dawn_cache_d3d12.db`), so a second run loads it instead of compiling.
* DXC (`dxcompiler.dll` + `dxil.dll`) is usually faster on big shaders but would mean building it with Dawn
  (`DAWN_USE_BUILT_DXC=ON`: LLVM-based, a much longer build) and shipping `dxcompiler.dll` (tens of MB, LLVM
  licence) and `dxil.dll` (Microsoft's validator / signer, under Microsoft's redistribution terms). Not done:
  left open as a project decision.
* Inferred, not measured: FXC compiles of aurora's GX shaders take tens to hundreds of milliseconds each, so the
  45 pipelines of battle 2001's first frame took seconds on one thread. With the list, they are compiled during
  the logos and the title; with four threads and the wait, a scene missing from the list costs a hitch, not
  black frames.

### Log lines

* `[gfx] pipelines: N known configurations (bundled list + per-user cache), M queued for warm-up, T compile
  threads, wait budget B ms per frame, stamp S` (first frame).
* `[gfx] pipeline warm-up done at frame F (X s): N pipelines compiled, Y s compile time on T threads, slowest Z ms`.
* `[gfx] frame F: waited X ms for N pipelines` (each frame that waited; the first 200 such lines), with
  `budget used up (K still compiling)` and `K draws skipped (pipeline not ready)` when that happened.
* `[gfx] pipelines at frame F: ...` every 600 frames when something changed: totals of compiled pipelines, those
  a draw asked for before they were ready, time waited, budget ends, draws skipped, queue lengths.
* `SWV_TRACE=pso`: one `[pso]` line per frame in which anything changed (compiled, missed, waited, skipped,
  queue lengths, compile time).
