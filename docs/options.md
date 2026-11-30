# PC settings

The brief for this screen (project decision, session 13): an expanded options menu with 1. fullscreen / windowed,
2. English / Japanese audio and text, 3. separate volumes for voices, music and sound effects. On the second point:
the original names (from PS2 disc 2), the Japanese audio (movies included) and subtitled movies are one package:
either all of the undub, or the standard Wii retail release.

This file has two parts: what the settings are and how to use them, then how they were designed and why.

## For players

### Where they are

The game's own Options screen (main menu → Option; while playing: Plus → Option) is unchanged: text speed, text
advance, sound (stereo / mono), voice on / off, rumble, Cameratron ringtone. Those belong to the game and are
stored with its save, as on the Wii.

The port's settings are a second screen, **PC Settings**. Open it

- with **HOME**: the Guide button of a gamepad, Backspace on the keyboard. The Wii's HOME Button Menu does not
  exist on the PC, so the button is the port's: it opens the screen anywhere, also where the Wii would refuse
  the HOME menu (movies, saving);
- with **F1** at any time;
- on a gamepad whose Guide button the system keeps for itself (Steam, the Xbox Game Bar): hold **both stick
  buttons** (L3 + R3) for half a second;
- from the game's Options screen with Minus (Tab; Back / View on a gamepad), or by clicking the "PC settings"
  label in the lower left corner of that screen.

The game is held while the screen is open: nothing moves, timers do not run, movies stop with their sound;
music and voices that are already playing go on, so a volume change is heard at once. Close it with B (X on the
keyboard, right mouse button), HOME, Esc, F1, L3 + R3, the "Close" button or a click outside the panel.
"Exit game" quits the game from here, after a question that has to be answered with Yes.

| Input | Keyboard | Gamepad | Mouse |
|---|---|---|---|
| select a row | Up / Down (arrows or W / S) | D-pad or left stick | move over it |
| change it | Left / Right | D-pad or left stick | click the value (left quarter: back), drag a volume bar |
| confirm (buttons; next value) | Space | A | click |
| close | X, Backspace, Esc, F1, Tab, Enter | B, Guide, L3 + R3, Back, Start | right button, click outside |

### The settings

| Row | Values | Default | Notes |
|---|---|---|---|
| Display mode | Windowed / Fullscreen | Windowed | Fullscreen is a borderless window of the desktop's size; the desktop's resolution is not changed and the picture keeps its 4:3 shape (bars at the sides). **F11** and **Alt+Enter** (either Alt key, either Enter key) switch at any time; that Enter does not reach the game. The window's size is remembered |
| Internal resolution | Automatic, 1x … 6x | Automatic | the resolution the game is rendered at before it is scaled to the window, in multiples of 640x480. Automatic: the smallest multiple that covers the picture. 1x is the Wii's ([deviation 2](deviations/README.md)) |
| Lighting | Corrected / Wii original | Corrected | everything the port does to the lighting beyond the Wii: additive glows fade out to nothing ([deviation 1](deviations/README.md)) and the PS2 version's glare is drawn where the Wii leaves it out, the main menu's ring of lights ([deviation 14](deviations/README.md)). Wii original: as the Wii draws. Takes effect at once. Called "Glow edges" (Soft / As on the Wii) before |
| Text edges | Sharp / Sharp, solid outline / Original | Sharp, solid outline | above 1x only: Sharp draws the game's text with crisp edges and a joined outline; Sharp, solid outline also turns the outline of outlined text (movie subtitles) into one even, opaque border with a round rim instead of translucent overlapping copies; Original magnifies the font with the Wii's soft filtering. 1x is the same either way ([deviation 11](deviations/README.md)). Sharp is checked at every start (below, "Start-up check of the text edges"); if the check fails the text is drawn as Original for that run |
| VSync | Off / On | Off | off: the game paces itself at 59.94 frames per second, as before |
| Graphics backend | Windows: Automatic / Vulkan / Direct3D 12 / Direct3D 11; Linux: Vulkan (greyed: the only one) | Automatic | how the game draws: see "Graphics backend" below. The row shows the setting and what this run uses ("Automatic  (using Vulkan)"). Takes effect at the next start |
| Master | 0–100 % | 100 % | everything |
| Voices | 0–100 % | 100 % | what the game plays on its two voice players: the spoken lines of story scenes and battles |
| Music | 0–100 % | 100 % | what the game plays on its music player |
| Sound effects | 0–100 % | 100 % | everything from the game's sound archive: menu and battle sounds, jingles |
| Movies | 0–100 % | 100 % | the sound track of the animated movies (voices, music and effects in one track) |
| Stick deadzone | Standard, 0–50 % | Standard | see "Controller" below. While the row is selected the panel shows the left stick live |
| Map walking | Free (360°) / Original (Wii) | Free | walking around on the free-movement maps: see "Controller: map walking" below ([deviation 12](deviations/README.md)). Takes effect at once |
| Game version | US Wii release / Undub | what was installed first | see below. Takes effect at the next start |
| Defaults | | | display (text edges included), volume and controller rows back to the defaults; the graphics backend and the game version are left alone |
| Close | | | back to the game |
| Exit game | | | asks "Exit the game? Unsaved progress will be lost." (No is selected; Left / Right, A; B or Esc = No), then quits the way closing the window does. A save that is being written is finished first |

100 % is exactly the game's own level: at the defaults the sound output is sample for sample what it was
before these settings existed. The volumes only turn down.

### Window

- **First start** (no `window=` in the settings file): a normal window with a title bar, resizable and movable,
  centred in the usable area of the primary display (the desktop without the task bar or panels). Its size is the
  largest 4:3 size in steps of 160x120 that fits in 90 % of that area, at least 640x480: 1120x840 on a 1920x1080
  desktop with a task bar, 1280x960 without one, 1600x1200 on 2560x1440. The picture always fills the window, with
  bars where the window is not 4:3.
- **Later starts:** the size and the position the window had at the end of the last run (`window=`,
  `window_pos=`). A position that is no longer on a display, or that would put the title bar above the top of the
  usable area or the window under the task bar, is moved onto the usable area of the nearest display; a window
  larger than that area is made smaller. Wayland does not let a program place its window: there the compositor
  places it, and no position is recorded.
- **Fullscreen** only when it was chosen (the row above, F11, Alt+Enter, `fullscreen=1`, `--fullscreen`). Leaving
  it gives back the window's size and place.
- Display scaling (125 %, 150 %, 200 % on Windows; HiDPI on Linux) changes nothing of this: the sizes are those
  the system reports for the window, and the picture fills it.

Until session 21 the window was created at the top left corner of the desktop (aurora was given the position
0,0, which also puts the title bar above the screen on Windows, so the window could not be moved) and 640x480 by
default. See `docs/bringup.md`, "Session 21 — win2".

### Log file

Everything the program prints (the port's lines, aurora's, the game's) is also written to **`sakurawars5.log`**,
next to the settings file `sakurawars5.ini`, i.e. in the installation folder of an installed game (the folder
with `sakurawars5.exe` / `sakurawars5`). If that folder cannot be written, the file goes to `logs\` in the
per-user folder (`%APPDATA%\SakuraWarsV\logs` on Windows, `~/.local/share/SakuraWarsV/logs` on Linux; see "Where
the game keeps things"). The previous run's log is kept as
`sakurawars5.1.log`; a log stops growing at 64 MB. The first line names the file. `--log FILE` (or `SWV_LOG=FILE`)
writes it elsewhere, `--log off` writes none.

When reporting a problem, send `sakurawars5.log` (and `sakurawars5.1.log` if the problem was in the run before).
Its `[display] backend` lines say which graphics backend was chosen, which were tried before it and why they could
not be used (see "Graphics backend"). Its other `[display]` lines (at start and at frame 120) say which graphics
backend and adapter were used, the window's
size in window units and in pixels, the display scale, the window's position, fullscreen or not, the internal
render size, the text-edge setting and the result of the start-up check; the `[boot] window:` line says how the
window was sized and placed and what the display's usable area was. The `[gfx] pipeline...` lines say how
many render pipelines (the compiled shaders for each combination of render state) were known and compiled in the
background at start, when that warm-up finished, and every frame in which the game waited for a pipeline still
being compiled (`[gfx] frame F: waited X ms for N pipelines`); see "Shader caches" below.

### Shader caches

The first time a scene is drawn on a computer, the game compiles its shaders (render pipelines). The game comes
with a list of the ones it uses and compiles them in the background from the moment it starts (logos, title);
everything compiled is also kept, so later runs start with it ready:

| File | Where |
|---|---|
| `pipeline_cache.db` (which pipelines this computer has used) and `dawn_cache.db` (the compiled shaders; Direct3D: `dawn_cache_d3d12.db`, `dawn_cache_d3d11.db`, one per backend) | `cache` in the per-user folder: Windows `%APPDATA%\SakuraWarsV\cache`; Linux `~/.local/share/SakuraWarsV/cache` (`$XDG_DATA_HOME/SakuraWarsV/cache`) |
| `initial_pipeline_cache.db` (the list that comes with the game) | the installation folder, next to the program |

Deleting the files in the first row is safe (with their `-wal` / `-shm` companions, while the game is not
running; or the whole `cache` folder): the next start compiles everything again, which on Direct3D 12 can make the first scenes wait for a
moment. If a new scene ever hesitates, the log tells why (`waited ... ms`). The list of pipelines does not depend on
the graphics backend, so after a switch of backend the warm-up works as before; only the compiled shaders of the
new backend are made once (each backend keeps its own file, so switching back finds its shaders still there).

### Graphics backend

The game draws through Dawn (WebGPU), which can use several of the system's graphics interfaces ("backends").

- **Windows, Automatic** (the default): **Vulkan**, else **Direct3D 12**, else **Direct3D 11**. Vulkan first since
  session 23 (project decision): it is the backend most testing used (Linux, and the Windows build under Wine), and
  on Direct3D 12 every new shader is two FXC compiles, which made the first scenes slow on the test PC. A
  backend is passed over when it cannot be started: no Vulkan driver (`vulkan-1.dll` missing; it is loaded at run
  time, so a missing one is an error message in the log, never a system dialog), no adapter, only a software
  renderer (Microsoft Basic Render Driver, WARP, llvmpipe), Microsoft's Vulkan-on-Direct3D-12 layer "Dozen" (Direct3D
  12 is then used directly), a device or swap chain that cannot be created, or any WebGPU error while it is set
  up. With two GPUs (integrated + discrete) the high-performance one is asked for on every backend, as before.
  The log says what happened, for example
  `[display] backend: Vulkan unavailable (...reason...), using Direct3D 12; setting automatic; adapter ...`.
- **Windows, Vulkan / Direct3D 12 / Direct3D 11**: that backend is tried first; if it cannot be started the
  others follow in the automatic order and the row shows it (`Direct3D 12  (failed; using Vulkan)`), the help
  line says why. A start on another backend was judged better than a black or failed start (and the user may not
  be able to reach the screen to change the setting back). `backend_auto_avoid=` does not apply to the chosen
  backend itself.
- **Linux**: Vulkan, the only backend of the Linux build (the row is greyed).
- **After start-up:** if the graphics device is lost or a WebGPU error is reported in the first 600 frames (10
  seconds) on an automatically chosen backend, that backend is written to `backend_auto_avoid=` in the settings
  file and tried last from the next start on; the game ends with a message (`The next start will use Direct3D 12`).
  The same happens when a start on a backend never reaches frame 600 because the program crashed, hung or was
  killed (a marker file `sakurawars5.starting` next to the settings file, removed at frame 600 and at every normal
  exit), and when the driver crashes inside a backend's start (Windows: the program then ends with a message,
  `[display] backend: Direct3D 11 crashed while starting (exception 0x...)`, instead of the system's crash
  report; a crash cannot be survived in the same process, so the next start goes on with the next backend). A backend that is tried last and then works again for 600 frames (nothing before it in the order did) is
  taken off the list. Choosing a backend in the row forgets the list. With a chosen backend nothing is
  recorded.
- **Nothing works:** a message names every backend and its reason ("No graphics backend could be started ...";
  a dialog on Windows) and the program ends with exit status 4 (not 3: that is what an abort gives on Windows).
  A fatal graphics error later in the game also ends it with a message and status 4 instead of an abort. Until session 23 aurora fell back to its Null backend
  in that case, a window that stays black.

The setting is `backend=auto|vulkan|d3d12|d3d11` (older spellings such as `dx12`, `direct3d11`, `vk` and any
case are read too; `null` is the development backend that draws nothing, as `--null`). For one run:
`--set backend=d3d12` or `SWV_BACKEND=d3d12`. An existing `backend=vulkan` line (an earlier README suggested it as
a work-around) keeps working; it now means "Vulkan first". The installer writes no `backend=` line.

For tests: `SWV_BACKEND_TEST_FAIL=vulkan,d3d12` refuses those backends as if they had no usable adapter;
`SWV_BACKEND_TEST_LOST=F` makes Dawn lose the device at frame F.

### Start-up check of the text edges

At every start, before the game draws, the port draws a small test card through the same shader as the game's
text (a palette texture like the font's, magnified 4.5x and 1.5x, filtered as on the Wii, with the sharp edge, and
as an outline copy) into an offscreen picture, reads it back and compares: where the filtered shape is clearly
inside or outside, the sharp copy must agree. The log says `text edges: start-up check passed` or `FAILED`; on a
failure the text is drawn as Original for the whole run, whatever the setting says. The text is also drawn as
Original when the game's font palette would make sharp text vanish (its alpha does not reach 3/4; log line
`the font palette ... reaches alpha ... only`). `--text-test FILE.png` (or `SWV_TEXT_TEST=FILE.png`) also saves
the card: three columns Original / Sharp / Outline, the 4.5x row above the 1.5x row, white on black;
`SWV_TEXT_TEST=off` skips the check.

### Controller: stick deadzone

For a gamepad whose sticks do not rest exactly in the centre ("drift").

- **Standard** (default): the left stick (the Nunchuk stick) is ignored while it is within 24 % of the centre, all
  around, and passed on unchanged beyond that (no rescaling: it jumps to the real value). Until session 19 the same
  24 % were cut from each axis on its own, which also dropped the small part of a push just off an axis; outside
  the circle the values are the same as then. The right stick (the pointer) still ignores 24 % per axis.
- **0–50 %**: a round dead zone for the left stick (the Nunchuk stick: movement, menus, the left dial). Inside
  the radius the stick counts as centred; outside it the rest of the travel is stretched to the full range, so
  a full push is still a full push in every direction and small movements start from zero instead of
  jumping. The right stick (the pointer) ignores the same percentage per axis.

While the row is selected, the panel shows a small stick display: the ring is the dead zone, the dot is the
stick as the controller reports it, the cross is what the game is given, with both as numbers. Let go of the
stick and raise the value until the cross stays in the centre. On this row the stick itself does not move the
selection (use the D-pad or the keys). A change shows as soon as the stick moves at all.

The game has a dead zone of its own on top, as on the Wii, and it is not changed: where it turns the stick
into directions (menus, choices) it ignores each axis below 37.5 % of the value it is given (48 of 128) and
takes 50 % as "pressed". Because the port rescales, the two do not simply add: with a port dead zone of d, a
direction registers at d + 0.5 x (1 - d) of the stick's travel, which is 50 % at d = 0, 55 % at 10 %, 60 % at
20 %; full deflection always arrives as full. Where the game uses the analog value itself, the port's dead
zone is the one that shapes it; which screens read which value was not traced.

### Controller: map walking

On the free-movement maps (walking around the theatre, the city) the game's per-axis dead zone also shapes the
direction, on the Wii as well: the host walks along the stick's vector after each axis below 37.5 % has been set
to 0. Near an axis the walk therefore snaps to that axis, and at part deflection only a narrow band around the
diagonals is left, so the walk feels like eight directions (`docs/bringup.md`, "Session 19 — walk").

- **Free (360°)** (default): the host's stick gets one round dead zone of the same 37.5 % instead; beyond it the
  host walks exactly where the stick points. A part push walks, a full push runs, as before (the game's own
  thresholds on the stick's length).
- **Original (Wii)**: the game's handling, unchanged.

Only the host's walking on these maps changes; menus, choices, LIPS, the Cameratron and battles are not affected.
W A S D on the keyboard are digital and still give eight directions. `map_walk=` in the ini, `SWV_MAP_WALK=free|
original`. [Deviation 12](deviations/README.md).

### Game version: US Wii release or Undub

Two versions of the game data can be installed side by side, and this row chooses between them:

- **US Wii release**: the disc as sold. English voices, the names of the English dub, movies without subtitles.
- **Undub**: the data of an undub image (`sakura-wars-v-wii-undub`): Japanese voices, Japanese sound in the
  movies, the characters' original names in text and artwork, and subtitles in the movies.

It is one switch, a package: voices, names and subtitles are not selectable separately (why: "Design", below).
The row can be changed only when both versions are installed, which means installing the undub with the game
or adding it later, from an undub image or made from the PlayStation 2 disc 2 ([installer.md](installer.md)); in
the installer's window, or on the command line:

    swv-install --disc US-IMAGE --undub-disc UNDUB-IMAGE --dest FOLDER
    swv-install --dest FOLDER --ps2-disc PS2-DISC2.iso [--jpn-disc JAPAN.iso]     # added later, from the PS2 disc

With one image installed the row shows that version and is greyed out, and its description says how to add the
other. The change takes effect the next time the game is started (the screen says so); nothing changes in the
running game. Save games do not depend on the version: a save made with one loads with the other.

### Where the game keeps things

Everything the game keeps for a user is in **one folder**, the per-user folder, with a sub-folder for each kind of
file. Only the settings file and the log stay with the program (an installed game: its installation folder).

| What | Where | Change it with |
|---|---|---|
| the per-user folder | Windows: `%APPDATA%\SakuraWarsV` (`C:\Users\NAME\AppData\Roaming\SakuraWarsV`); Linux: `$XDG_DATA_HOME/SakuraWarsV`, without `XDG_DATA_HOME` `~/.local/share/SakuraWarsV` | `--user-dir DIR`, `SWV_USER_DIR` (moves all four sub-folders) |
| `save` — the save: `savefile.dat`, `banner.bin`, `tmp` (the Wii's NAND save) | `…\SakuraWarsV\save` | `--save DIR`, `SWV_SAVE_DIR`: the folder that holds `savefile.dat` itself |
| `config` — `input.json` (the input bindings of the graphics layer aurora) | `…\SakuraWarsV\config` | (with the per-user folder) |
| `cache` — `pipeline_cache.db`, `dawn_cache.db`, `dawn_cache_d3d12.db`, `dawn_cache_d3d11.db` (+ `-wal` / `-shm`): the shader caches ("Shader caches") | `…\SakuraWarsV\cache` | (with the per-user folder) |
| `logs` — `sakurawars5.log`, `sakurawars5.1.log`, only when the program's folder cannot be written ("Log file") | `…\SakuraWarsV\logs` | `--log FILE\|off`, `SWV_LOG` |
| settings `sakurawars5.ini` (and the short-lived `sakurawars5.starting`, see "Graphics backend") | the folder the game is started from, else next to the program | `--config FILE` |
| log `sakurawars5.log` | next to `sakurawars5.ini`, else `logs` above | `--log FILE\|off`, `SWV_LOG` |
| `initial_pipeline_cache.db` (the shipped pre-warm list, read only) | next to the program | |
| F8 screenshots `sakurawars5_NNN.png` | the folder the game is started from | |
| the installer's unpacked copy (Windows setup program only) | `%LOCALAPPDATA%\SakuraWarsV-installer` | `--setup-clean` deletes it |

Sub-folders are made when first needed (`save` at the first start, `config` and `cache` when the graphics layer
starts, `logs` only when used); with `--save` / `SWV_SAVE_DIR` no `save` folder is made. On Linux the caches stay
in this folder too (not in `$XDG_CACHE_HOME`): one folder for everything was a design decision (session 24).
Paths with characters outside the system's ANSI code page (a Windows user name such as `Jörg` or `桜`) work, for
these folders and for the game data, the installation and the screenshots (session 25): the port passes file names
as UTF-8 and opens them with the wide Windows functions; long paths too (`docs/windows_build.md`, "File names").
`sakurawars5.ini` is UTF-8.

Before session 24 saves were directly in `SakuraWarsV` and the graphics layer's files in a second folder,
`Sakura Wars V` (with spaces). Those are not read any more and nothing is moved automatically: to keep an old save,
move `savefile.dat` and `banner.bin` into the `save` sub-folder (the log says so once, at a start where the old
file exists and `save` does not); the old `Sakura Wars V` folder can be deleted (its caches are rebuilt, its
`input.json` can be moved into `config`).

### Where the settings are kept

In `sakurawars5.ini`, the file that also names the data folder: the one in the folder the game is started from,
else the one next to the program (an installed game has it there); `--config FILE` names another. The game
rewrites the file when a setting is changed in the screen, when the display mode is switched with F11 /
Alt+Enter, and at exit if the window was resized. Lines it does not know are kept. If the file cannot be
written the settings last for the run, and the log says so.

| Key | Values | Meaning |
|---|---|---|
| `fullscreen` | `0`, `1` | display mode |
| `window` | `WxH` | size of the window when not fullscreen (absent: chosen from the display, see "Window") |
| `window_pos` | `X,Y` | where the window was at the end of the last run (the top left corner of its inside, in desktop coordinates); not written on Wayland |
| `render_scale` | `auto`, `1`…`8`, `0` | internal resolution; `0` = the window's own size (not offered in the screen) |
| `lighting` | `corrected`, `wii` (also `1`, `0`) | lighting. An ini of an earlier release has `soft_glow=1` / `0` instead: it is read when `lighting=` is absent, and the next save writes `lighting=` in its place |
| `text_edges` | `sharp`, `solid`, `original` (also `1`, `0`) | text edges (`solid`: Sharp, solid outline) |
| `vsync` | `0`, `1` | |
| `volume_master`, `volume_voice`, `volume_music`, `volume_sfx`, `volume_movie` | `0`…`100` | per cent |
| `stick_deadzone` | `standard`, `0`…`50` | stick dead zone, per cent |
| `map_walk` | `free`, `original` (also `1`, `0`) | map walking |
| `game_version` | `us`, `undub` | the version to use; ignored (with a log line) when that version is not installed |
| `backend` | `auto`, `vulkan`, `d3d12`, `d3d11` (`null`: development) | graphics backend; see "Graphics backend" |
| `backend_auto_avoid` | `vulkan`, `d3d12`, `d3d11`, comma-separated | written by the game: backends that failed after start-up and are tried last by Automatic. Deleting the line (or choosing a backend in the screen) tries them again |
| `data`, `data_version`, `overlay`, `installed_with` | | written by the installer: the data folder, which version it holds (`us`, `undub`), the folder with the other version's files, and the installer release that wrote them. Not settings. `data_version` and `overlay` are used only while the data folder in use is the one `data=` names: with another folder (`--data`, `SWV_DATA`) that folder is read as it is |

A key that is absent has its default. For one run, a value can be overridden without changing the file:
`--fullscreen`, `--windowed`, `--window WxH`, `--game-version us|undub`, or `--set KEY=VALUE` for any key above
(`--set window_pos=X,Y` too);
the environment variables `SWV_RENDER_SCALE`, `SWV_LIGHTING` (its older name `SWV_SOFT_ADDITIVE` works too), `SWV_TEXT_EDGES`, `SWV_MAP_WALK`,
`SWV_GAME_VERSION` and `SWV_BACKEND` do the same. An
overridden value is shown in the screen and is written to the file only if it is then changed there.

## Design

### A. Where the options live

**The game's Options screen cannot take new rows.** `SysOption` (decomp `src/auto/text_800CF5F4.cpp`) does not
draw text: the screen is one pre-rendered animation, `IF/ECATCH/option.dia`, played by the game's animation
player. Every row is a set of animation tracks ("momlist" ids `0xB + row`, `0x1F + row`), each value and each
highlight state is a frame of art in that file, the cursor positions are tracks 4, 6 and 7, and "Default" and
"Back" are tracks `0x29` and `0x2A` (`fn_800D0DDC`, `fn_800D0A24`, `fn_800D0CD0`). The menu model behind it
(`SysOption_CreateMenu`) has exactly the nine entries the art has. A tenth row would need new art in the
game's style and edits to a data file of the disc, which the port neither has nor ships. Text drawn over the
screen at run time with another font would be a foreign body in the middle of baked artwork.

| Considered | Verdict |
|---|---|
| New rows or a "PC" page inside `SysOption` | not possible without new art in `option.dia`; rejected |
| A second game screen built from the game's menu classes and font renderer | the game's menus are all art-driven (`.dia`); its text renderer draws message-window text, not widgets. A lot of new game-side code under `TARGET_PC` for a weaker result |
| **A port screen drawn with aurora's Dear ImGui, opened from the game's Options screen and by F1** | **chosen** |

aurora ships Dear ImGui (1.91.9) and renders it over the picture at the window's resolution, so the screen is
sharp at any window size and independent of the game's internal resolution. Only ImGui's draw lists are used:
the panel, rows, bars and text are drawn by `src/main/pc_options.cpp` itself, in its own colours, with ImGui's
built-in font at whole multiples of its 13-pixel size (the largest multiple that fits the 4:3 picture, so the
text is never blurred). No game art, no font file.

**Input.** The screen does not use ImGui's keyboard / gamepad navigation. It reads the same emulated Wii Remote
the game reads (`swv_input_poll` in `platform/gfx/src/input.cpp`), so every device and binding that works in
the game works here, with the game's meanings: D-pad / stick, A, B. The mouse is taken from ImGui (position,
left button), plus Esc and F1 from the SDL event stream. The left mouse button is also the remote's A; inside
the screen it acts only through the pointer.

**Holding the game.** While the screen is open, `swv_frame_present` (`platform/gfx/src/vi.cpp`) does not return
to the game: it presents the game's last picture again every 1/60 s with the screen on top (aurora keeps the
XFB), and moves the VI clock on by the time spent, so the game sees no jump in its retrace counter. The game
therefore reads no input and no timer runs (a timed choice cannot run out behind the screen). Movies are held
with it (`swv_cri_hold_movies`: picture clock and sound together, the game's own pause state is kept);
streamed music and voices keep playing. When the screen closes, the game gets no buttons until all have been
released once, so the press that closed it does not act in the game. The frame buffer keeps its size while
the game is held (a change of the internal resolution, or of the window by going fullscreen, is applied to the
game's frame buffer when the screen closes), so the picture behind the panel stays.

**HOME.** On the Wii, HOME opens the HOME Button Menu: `GnkHbm_Calc` (decomp `src/auto/homebutton.cpp`) sees the
button on pad 0, and if the menu is allowed at that moment it pauses and mutes the sound, switches the pointer
on and runs the menu; if it is forbidden (`GnkHbmDisable` / `GnkHbmBlock`: the save screens set it, and it was seen in
movies) it fades the "HOME not available" icon in and out. On the PC the game no longer acts on the button at
all: `GnkHbm_Calc` treats it as not pressed (`TARGET_PC`), so neither the menu's preparation nor the icon ever
starts, and the port reads the button itself (`pc_options.cpp`: the HOME bit of the pad the game reads) and
opens its screen. The first version of this kept the game's "forbidden" moments and showed the icon there; that
was dropped (decision after the first test on a real desktop).

Why the Wii forbids the menu there, and why the port does not need to: the HOME menu can leave the game (to
the Wii Menu, or reset) and needs the disc and the sound system for itself, which must not happen in the
middle of a save or under a streaming movie. The port's screen does neither. It only stops the game's main
loop between two frames. A save is a sequence of file operations that each complete inside one call of the
game (`platform/rvl/src/nand.cpp` is synchronous), so a held game is simply between two of them and carries on
afterwards; a movie is held with its sound and resumes in step (measured). And leaving the game from the
screen goes through the game's own shutdown, which waits for a save (below).

Because many systems reserve a gamepad's Guide button, there is a second gamepad way: both stick buttons held
for 30 frames. Those are bound to "shake" and "pointer to the centre", and no screen of this game reads a
shake; Plus + Minus was not used because each of them opens a game menu on its own.

**Exit game.** The button asks first ("Exit the game? Unsaved progress will be lost.", No selected), then
writes the settings file, closes the screen and does what the window's close button does: the game's power
callback is called, the game notices at its next frame (`GnkCheckShutdown`), prepares the reset and calls
`OSShutdownSystem`, and the port's exit handler stops the CRI server and the audio device and ends the process
with status 0. The game itself refuses to shut down while its "no reset now" flag is set, which is exactly
while it writes a save (`lbl_8056FCE8`, set and cleared around the save in `text_800D1A60.cpp` /
`text_800D4234.cpp`); so an exit asked for during a save happens when the save is complete.

**Reaching it from the game's Options screen.** One hook in `SysOption_State3` (`TARGET_PC`): each frame the
screen takes input it calls `swv_pc_options_screen()`. The port then draws its "PC settings" label in the
empty lower left corner of that screen, and opens the PC settings on Minus or on a click on the label; the
hook's return value makes the game's screen skip its own input for that frame. Nothing else of the game is
touched; the Wii build is unchanged (`main.dol` matches).

**Persistence.** Per installation, in `sakurawars5.ini` (above). The game's own options stay in the save.
`src/main/pc_settings.cpp`.

### B.1 Display

Fullscreen is SDL's desktop fullscreen (`SDL_SetWindowFullscreen` with no fullscreen mode set: a borderless
window of the desktop's size). The 4:3 letterboxing is aurora's viewport policy, as before. Internal resolution
and glow edges were environment variables only (`SWV_RENDER_SCALE`, `SWV_SOFT_ADDITIVE`); they are settings now
and can be changed while the game runs (`swv_gfx_set_render_scale`, `swv_gfx_set_soft_additive`); the variables
still work and win over the file. Glow edges became "Lighting" (`lighting=`, `swv_gfx_set_lighting`,
`SWV_LIGHTING`) when the PS2's glare of the main menu was restored under the same choice (deviation 14). VSync is aurora's `aurora_enable_vsync`. Text edges (added in session 18,
`swv_gfx_set_text_edges`, `SWV_TEXT_EDGES`) work the same way and take effect at the next text drawn; the
default is Sharp by design decision ("sharpen the font texture's edges above 1x"). The third value, Sharp with
a solid outline (session 27, `swv_gfx_text_outline_solid`), is asked by the game's text draw at every text drawn;
it is the default since session 27 (owner's decision).

The graphics backend (session 23) cannot change while the game runs: aurora creates the device once. The row
therefore works like Game version (next start). The order and the fallback live in `src/main/pc_backend.cpp`;
aurora tries exactly the port's order and returns instead of aborting when none works
(`cmake/patches/aurora-0007-backend-order.patch`, which also adds the adapter filter used against Dozen, fails an
attempt on any WebGPU error during set-up, and gives each backend its own Dawn cache file). In a 640x480 window
the panel's lines are drawn a little closer so that the added row fits.

### B.1b Controller

What happens to a stick today (found before changing anything): aurora cuts every gamepad axis below
8000/32767 = 24.4 % to zero and passes larger values through unscaled (`ProfileSettings`, applied per binding);
the Nunchuk stick is then quantised to 1/71; the game's `KPADSetFSStickClamp` call is ignored by aurora (its
arguments do not form a range), and the bridge adds nothing. The right stick moves the pointer with the same
24.4 % cut. Triggers become buttons at 95 %.

The setting keeps exactly that as "Standard": nothing is touched, not even aurora's controller profile, so the
default input is bit for bit what it was. (Session 19 changed this: "Standard" now sets the profile's left dead zone to 0 and the
bridge applies a round cut of the profile's former value, 24.4 %, without rescaling, to the Nunchuk stick; along
the axes and outside that circle the values are the same as before. The per-axis cut had made free map walking
snap at part deflection.) With a value, the bridge (`platform/gfx/src/input.cpp`) sets the
profile's left dead zone to 0 and the right one to the value (in memory only; the port never writes aurora's
profile file, and the original values are put back when the setting returns to Standard), and applies the
radial dead zone with rescaling to the Nunchuk stick of every sample the game or the settings screen reads.
One row for both sticks: the pointer stick only needs "do not creep", for which a per-axis cut is enough.
Triggers get no row: they are buttons with a fixed threshold and nobody has reported a problem.

One limitation: aurora re-evaluates an axis when its value changes, so after the setting is changed a stick
that sits perfectly still keeps its old result until it moves at all.

### B.2 Game version

**What differs.** The current undub image differs from the retail disc in 325 data files (found by comparing
every file of the two images; plus `main.dol`, which the port does not use):

| What | Files | Carries |
|---|---|---|
| `DISK1/MOVIE/*.sfd` | 110 | picture and sound in one file. Most are the Wii picture with the Japanese sound track; some are the whole PlayStation 2 movie |
| `DISK1/VOICE/vl0.afs`, `vl1.afs` | 2 | every voiced line |
| story and battle scripts (`MARS/SCRIPT/*.msX`, `SLG/**/slg_ev*.msb`, `slg_bs*.bs`; chunk `MSCR`) | 125 | the scene's instructions and its text in one chunk: which lines exist, what they say, which voice entry each plays |
| text tables (chunk `GTPA`: battle info panels, gardens, gallery titles, message log, `firstread.bin`) | 48 | text. In `firstread.bin` the only difference is the movie subtitle table |
| textures (chunk `HTSF`: unit turn banners, `e03.htx`, `opt_vr.bin`, `trustchart.dia`) | 21 | names drawn as art |
| battle map scripts (`slg_garden_*.gdn`, chunk `GHSL`) | 13 | script data |
| `option.dia`, `saveload.dia`, `continue.dia`, `tcvr.bin`, `MRS_GRBIND.DAT`, `MRS_EFF0003.bfX` | 6 | art and bind tables |

**Why one switch.** The brief asked for a package, and the data says the same. A "voices" and a "text" setting
would have to cut through files that hold both: a script file carries the lines *and* the voice entry each one
plays (in one scene the Japanese version drops a line, so its script is shorter); a movie carries picture and
sound; names are also in textures. Any mixed combination would be a version that never existed on a disc and
was never tested by anyone. So the port uses either the pure retail tree or the complete set of the undub's
files. There is no key that mixes them.

**Data layout: a base tree and an overlay.** Two full trees would cost 12 GB; the two versions share 3,059 of
3,384 files. So an installation has

    data/files/            the base: the complete tree of the image that was installed first
    data/undub-files/      the overlay: only the files of the other version that differ (4.0 GB), same paths
                           (data/us-files/ when the base is the undub)
    data/undub-files/swv-overlay.txt     the overlay's file list

and `sakurawars5.ini` names them: `data=`, `data_version=us|undub`, `overlay=`. When the version in use is not
the base's, every file open looks in the overlay first: `resolve_path` in `platform/cri/src/cri_core.cpp` (the
game reads its data through the CRI file layer: ADXF, ADXT, Sofdec), and the DVD index in
`platform/rvl/src/dvd.cpp` (not used by the game for data, kept consistent). The sound archive is read
directly and is the same file in both versions.

**All or nothing.** The overlay is used only if it is complete. The installer writes `swv-overlay.txt` last,
with one line per file (size and path) and a closing `complete=N`; the game checks at start-up that the list
is there, belongs to this base (`version=`, `base=`), is closed, and that every file exists with its size. If
anything is missing the other version is not offered: the row is greyed out with the reason, and a
`game_version=` that asks for it is ignored with a log line. A half-copied overlay is never half applied.

**When the switch takes effect: at the next start.** The version is fixed when the program starts. Reasons:
`firstread.bin` (which holds the movie subtitle text) and the table of the voice archive are read once at
boot and kept; scripts and text tables are loaded per scene and stay in memory; movies and voices are streamed
from files that stay open while they play. Switching the file source in a running game would mix the versions
until everything had been reloaded, and at the title screen the boot-time files would still be the old ones.
A restart is the one point where the whole set changes together. The settings screen therefore lets the row
be changed anywhere (it is only a stored value) and says "takes effect the next time the game is started".

**Subtitles** follow the data, as before ([deviation 5](deviations/README.md)): the undub's `firstread.bin` has
the subtitle text, the retail one has none.

**Saves.** A save holds flags, progress and photos, no text and no file names, so it is the same for both
versions. (A suspended scene from "Discontinue" resumes in the script of the version that is running; the two
versions' scripts differ in one known scene by one line. Not tested across versions.)

**Defaults.** The version in use is the base's unless the setting names the other one. A retail installation
behaves exactly as before; an undub-only installation too.

### B.3 Volume

**The game's own grouping is used**, not file names:

| Setting | What it scales | How the port knows |
|---|---|---|
| Voices | the two ADX players `GnkMsManager` creates for voices (`f450[0..1]`: `GnkMsPlayVoice`, `GnkMsPlayVoiceById`; the game's own "Voice ON / OFF" option and `GnkMsSetVoiceVolume` act on these) | the manager's constructor tells the CRI layer which player is which (`swv_cri_adxt_set_category`, `TARGET_PC` in `gnk_ms_manager.cpp`) |
| Music | the one ADX player it creates for BGM (`f680`: `GnkMsPlayBGM`, `GnkMsSetBGMMasterVolume`) | the same call |
| Sound effects | every sound started from the sound archive `sakurav.brsar` (`GnkMsStartSound`: `SysRequestAdvSE`, `SysSE_Play`, the battle sound requests). The archive has one player, `SE_PLAYER`, and is identical in the retail and the undub image, i.e. it holds no dubbed speech | all of `platform/snd`'s nw4r mixer |
| Movies | the ADX sound track of Sofdec movies | every movie voice of `platform/cri` |
| Master | the final mix | |

A movie's track is voices, music and effects already mixed, so none of the three sliders would be honest for
it; it has its own. What the game plays through its voice players counts as voice even if a particular file is
not speech (the game's "Voice OFF" silences the same set).

**Where the gain is applied.** In the mixers, per source, before the sum: in the CRI mixer each voice is
multiplied by its category's gain (`platform/cri/src/mixer.cpp`), the nw4r mix by the effects gain
(`swv_snd_mix`), the sum by the master gain (`platform/snd/src/snd_sdl.cpp`). A change is ramped linearly over
20 ms of output, so it cannot click. The game's own volume calls (fades, the Voice option, movie volume) work
as before underneath.

**At 100 % nothing changes.** While a gain is exactly 1.0 (and not ramping) the samples take the same code
path as before: no multiplication is done at all. The offline renders of the CRI and nw4r test tools are
byte-identical between the previous build and this one (see "Verification").

### Installer

`swv-install` takes a second image (`--undub-disc`, or `--disc` twice; either order). It identifies each image
(US release: original `main.dol` and file list; undub: the known patched `main.dol`), extracts the base tree
as before, and for the other image compares every file with the base file byte by byte and stores the ones
that differ in the overlay folder, with the list. No list of names is built in. An existing installation
keeps its base: giving it the other image later adds the overlay (and an overlay that no longer matches, for
example from an older undub image, is replaced: files that are not part of the new one are removed). Details:
[installer.md](installer.md).

### Developer builds

A build directory can have both versions without an installation of its own: run the installer once with
`--data` pointing at the extracted retail tree and a `--dest` outside the repositories; it writes only the
overlay there (the retail tree is read, never written). Then put the three lines `data=`, `data_version=us`,
`overlay=DEST/data/undub-files` into `sakurawars5.ini` in the build directory (build directories are ignored
by git). Started with another data root (`--data`, `SWV_DATA`, or a copy of the binary elsewhere, as the
`tools/dev_runs` scripts do) the game ignores those lines and reads that root as it is.

### What is not done

- Rebinding keys, widescreen, a HOME menu: not part of this request.
- "Window size" as an internal resolution (`render_scale=0`) is not in the screen: it brings back the seams
  deviation 2 describes. The ini key and `SWV_RENDER_SCALE=0` still select it.
- The screen has one layout; in a window lower than about 440 pixels the panel is taller than the picture.
- Switching to fullscreen with F11 was checked on a real Linux desktop (X11, IceWM); Alt+Enter was
  reported not to work on one X11 desktop, was not reproduced and was hardened (`docs/bringup.md`, session 13,
  "Addendum 2"); whether it now works on that desktop has not been reported.
- The Windows build has the same code. It has been run on real Windows on one PC (NVIDIA Quadro T2000): first in
  session 21 (window at the top left, text broken with Sharp: both fixed there); Vulkan (the default since session
  23) and Direct3D 11 draw the game there; Direct3D 12 drew it before the pipeline changes of session 22 and has
  not been run there since. No other GPU (AMD, Intel) and no other Windows installation has been tried.
- Real Japanese-language text (from the Japanese PlayStation 2 release) is not a goal (project decision) and not
  supported.

## Verification

See `docs/bringup.md`, "Session 13 — opt".
