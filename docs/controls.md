# Controls (PC port, default bindings)

The bridge (`platform/gfx/src/input.cpp`) always reports a **Wii Remote with a Nunchuk** to the game. Keyboard,
mouse and an SDL gamepad feed the same emulated remote, so all three work at the same time and a gamepad can be
connected or removed while the game runs.

At startup, and whenever a gamepad is connected or removed, the log (`sakurawars5.log`, and the terminal) shows
what was found:

    [input] startup: gamepads: 'Xbox 360 Controller' (045e:028e); the game sees a Wii Remote + Nunchuk (keyboard + mouse + gamepad)

`gamepads: none` means SDL sees no controller: check that the system does (`ls /dev/input/js*`, `lsusb`,
`bluetoothctl info`); a controller that the kernel has not registered cannot be used by any game. A joystick
without an SDL gamepad mapping is listed as ignored. Gamepad input is read while the game window has the focus
(SDL default; `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` in the environment lifts that).

`SWV_WPAD_DEVICE=core|nunchuk|classic` forces a device. `classic` reports a Classic Controller, driven by the
gamepad only: the game then ignores the remote's own buttons (`IzPadServer_MapButtons`, decomp
`text_8037F9D0.c`, case 2), so keyboard and mouse buttons do nothing. That is why it is not the default.

aurora's default bindings are in `extern/aurora/lib/revolution/wpad/provider.cpp` (gamepad B on East:
`cmake/patches/aurora-0004-gamepad-b-on-east.patch`).

## Keyboard / mouse (Wii Remote + Nunchuk)

| Key / mouse | Wii input | Battle (ARMS) | ADV / menus |
|---|---|---|---|
| Space, left mouse button | A | confirm, lock on, attack | advance text, confirm |
| X, right mouse button | B | hold to dash | back / cancel in menus |
| W A S D | Nunchuk stick | move | (LIPS analog) |
| Arrow keys | D-pad | Up/Down: rotate the action wheel (Normal / Special / Joint / Healing); Left/Right: switch target | menu cursor |
| Left Shift | Z | guard | |
| E | C | yell | |
| Tab | **−** (Minus) | **ARMS turn menu: Return / End Turn / Information / Situation** | |
| Enter | + (Plus) | system menu: Option / Discontinue / Help / Resume | |
| Backspace | HOME | **PC settings** (open / close) | **PC settings** |
| F1 | (none) | PC settings | PC settings |
| F11, Alt+Enter | (none) | window / fullscreen | window / fullscreen |
| 1 / 2 | 1 / 2 | | |
| Q, middle mouse button | shake | | |
| mouse position | pointer (IR) | | |

**Ending a turn:** press Tab (Minus), Down, then Space ("End Turn"). B is not a cancel in battle; on the Wii it is
the dash modifier, which is checked against the PPC asm of the unit's input handler (`fn_801A4B90`). From LOCKON,
moving the stick leaves the lock-on (back to MOVE) while the move gauge is not empty; otherwise use Minus → End
Turn.

## Gamepad (same Wii Remote + Nunchuk; Xbox layout names)

| Gamepad | Wii input | Battle (ARMS) | ADV / menus |
|---|---|---|---|
| A (South) | A | confirm, lock on, attack | advance text, confirm |
| B (East), right trigger | B | hold to dash | back / cancel in menus |
| Left stick | Nunchuk stick | move (on the free-movement maps in every direction: "Map walking" in the PC settings) | (LIPS analog) |
| D-pad | D-pad | wheel / target | menu cursor |
| Left trigger | Z | guard | |
| Left shoulder (LB) | C | yell | |
| Back / View | − (Minus) | ARMS turn menu (End Turn) | |
| Start / Menu | + (Plus) | system menu | system menu |
| Guide | HOME | **PC settings** (open / close) | **PC settings** |
| both stick clicks held 0.5 s | (shake + pointer centre) | PC settings, for when the system keeps the Guide button | PC settings |
| X (West) / Y (North) | 1 / 2 | | |
| Right stick | moves the pointer (IR) | | |
| Right stick click | pointer back to the centre | | |
| Left stick click | shake (remote) | | |
| Right shoulder (RB) | shake (Nunchuk) | | |

## PC settings, fullscreen

The port's own settings (display mode, internal resolution, volumes, game version) are on a screen called
**PC Settings**: [options.md](options.md) describes it. Open it with **HOME** (a gamepad's Guide button,
Backspace on the keyboard), with **F1**, by holding both stick buttons of a gamepad for half a second (for
systems that keep the Guide button to themselves), or from the game's Options screen with Minus or a click on
the "PC settings" label there. HOME works everywhere, also in movies and while saving (the Wii's "HOME not
available" icon is never shown). The game is held while the screen is open. Its "Exit game" button quits the
game after a question. In it: Up / Down select, Left / Right change, A (Space) confirms, B (X), HOME, Esc, F1 close;
the mouse works too. **F11** and **Alt+Enter** switch between window and fullscreen at any time. The screen
also has the gamepad's stick dead zone ("Controller").

## Story (ADV) input screens

All of them work with keyboard + mouse and with a gamepad; none reads the remote's motion sensor (the game's pad
layer has no acceleration query at all), so there is nothing to shake or swing.

| Screen | What it is | Keyboard / mouse | Gamepad |
|---|---|---|---|
| LIPS choice (timed) and plain choice | 1-3 lines of text | Up / Down (arrows or W / S), Space | D-pad or left stick, A |
| Analog LIPS | a gauge with five levels | hold Up / Down (the value stays), or W / S (springs back), Space | D-pad / left stick, A |
| Stick LIPS | two gestures at once on the two dials: holds, quarter / half / full turns, wiggles | left dial: W A S D; right dial: arrow keys (8-way, turn by rolling over neighbouring keys) | left dial: left stick; right dial: **D-pad** (not the right stick, which is the pointer) |
| Point and click (searching a room, the photo shop) | pointer + A | mouse, left button | right stick moves the pointer, A |
| Cameratron | viewfinder | W A S D aim, Up / Down zoom, Enter / Tab focus ring, Left Shift shutter | left stick, D-pad, Start / Back, left trigger |

The pointer is where the mouse is: the bridge rescales aurora's -1..1 to the range the game expects from a remote
(`platform/gfx/src/input.cpp`; the game maps `pos` with 200 units per unit around (320, 280)). The stick LIPS
with a keyboard's digital "stick" is the awkward one: circles have to be rolled over W-D-S-A and the arrow keys
at the same time; a gamepad is the better device for it.

With `SWV_WPAD_DEVICE=classic` the gamepad is a Classic Controller instead: East = a, South = b, North = x (ARMS
turn menu), West = y, Start/Back = +/−, LB/RB = ZL/ZR, triggers = L/R, both sticks. Not tested.

The ARMS roles listed come from the masks the SLG code tests: A 0x100010, dash 0x200020, yell 0x200040, guard 0x300, turn menu 0x80080, system menu 0x41000, wheel 1/2, target 4/8. They are read against the per-device mapping in `IzPadServer_MapButtons`.

## Testing aids (dev)

These exist to test the port (to reach a later battle quickly, to run the game unattended, to compare it with the
Wii). They are not part of the game, they change what happens in it, and they are off unless asked for.

Hotkeys while playing:

| Key | Effect |
|---|---|
| F5 | god mode on/off: player units take no damage in battles |
| F6 | attack x10 on/off: damage dealt by player units to enemies |
| F7 | fast-forward on/off (4x; movies and voices keep real time) |
| F8 | save a screenshot (`sakurawars5_NNN.png` in the current directory: the game picture at the internal render resolution, on every platform) |
| F9 | win the battle on/off: while a player unit is in control, the enemy units of the current area are destroyed one by one (see below) |

Command line: `--god`, `--attack MULT` (the same cheats from the start), `--win-battle [TURN]`, `--sequence N`
(New Game jumps to game sequence N, e.g. 2001 = first battle), `--autobattle` (plays battles and clicks through
text), `--fast`, `--save DIR` (separate save folder), `--frames N`, `--screenshot F:PATH`. Every option, hotkey
and environment variable is in the [reference](#reference-options-hotkeys-environment-variables) at the end of
this file; `sakurawars5 --help` prints the option names and the header of `src/main/main.cpp` has the same list.

The cheats hook the battle damage queue (`swv_dev_damage`, `src/main/dev_cheats.cpp`); each changed hit is
printed as a `[cheat]` line. Damage that does not go through that queue is not covered.

**Win the battle (F9, `--win-battle [TURN]`).** While it is armed and a player unit has been in control for 90
frames (turn menu closed, no event running or loading), one living enemy unit in the same area is destroyed the
way the game's own script instruction `slgUnitDamageInstantDeath` does it: `SlgUnitSys_AddKill` and the damage
review (camera on the unit, DESTROY, pull-out). The stage script then runs its own events, phase changes and
the ending, as after a kill by an attack; a boss goes down part by part, the body last. One line per unit:
`[cheat] win: ... destroying unit N (char C)`. With `TURN`, nothing happens before the stage's turn counter has
reached TURN in the current phase, so bosses and gimmicks act first. What it does not do for you:
- Other areas: only the area the unit in control is in (a unit destroyed elsewhere never finishes DESTROY). When
  the area is empty it prints `no enemy in area A, N in other areas`; use AreaMove.
- Objectives that are not kills: getting the stone bodies to the deck entrance (2006: a STAR pushes them by
  walking into them; the entrance is behind the start positions), destroying barriers that are map objects
  (2011). The cheat clears the enemies; the objective is still yours.
- Missions with a clock (2009: the theatre takes damage every round) are won only if the cheat starts early
  (no TURN).

Other aids for automated runs (see the header of `src/main/main.cpp`): `--autostart [HZ]` goes through the
title by itself (with a save present it loads slot 1); `SWV_AUTO_TITLE=N` picks main menu item N (0 New Game,
1 Load Game, 2 Continue, 3 Option, 4 The Free & Easy Day); `SWV_AUTO_SAVE=1` saves at every intermission
menu; `SWV_AUTO_CHOICE=N` shifts which row the autoplay takes in story choices; `SWV_AUTO_OBJECT=CHAR` /
`SWV_AUTO_GOAL=X,Z` make the battle autoplay go for map objects of that character id once the enemies of the
area are gone, and push them to a point (2006: `SWV_AUTO_OBJECT=20003 SWV_AUTO_GOAL=0,452`; 2011:
`SWV_AUTO_OBJECT=20046`, barriers, attacked like enemies). `SWV_SCRIPT_LOG=1` turns on the
game's own script log channel (it prints the instructions of the outermost script level only).

## Reference: options, hotkeys, environment variables

Everything the program reads, in one place. "dev" marks development and testing aids; they are off unless
asked for. Sources: `src/main/main.cpp` (options, hotkeys), `src/main/dev_cheats.cpp`,
`src/main/dev_autobattle.cpp`, `platform/*/src` (environment). A change there needs a change here.

### Command-line options

| Option | Effect |
|---|---|
| `--data DIR` | data root: the disc's `files` directory (the one that contains `DISK1`). Order: `--data`, `SWV_DATA`, `data=` in `sakurawars5.ini` (working directory, then next to the executable), the build's default |
| `--save DIR` | save folder, the one that holds `savefile.dat` (default: `save` in the per-user folder, see `--user-dir`) |
| `--user-dir DIR` | the per-user folder with the sub-folders `save`, `config` (`input.json`), `cache` (shader caches) and `logs` (default: `%APPDATA%\SakuraWarsV` on Windows; `$XDG_DATA_HOME/SakuraWarsV`, else `~/.local/share/SakuraWarsV` on Linux). [options.md](options.md), "Where the game keeps things" |
| `--config FILE` | settings file to read and write instead of `sakurawars5.ini` |
| `--window WxH` | window size for this run (default: the size it had last time; at the first start the largest 4:3 size in 160x120 steps that fits 90 % of the desktop's usable area, [options.md](options.md) "Window"); the 4:3 picture is letterboxed / pillarboxed |
| `--fullscreen`, `--windowed` | display mode for this run |
| `--game-version us\|undub` | which installed game version to use for this run ([options.md](options.md)); ignored with a log line if that version is not installed |
| `--set KEY=VALUE` | any setting of `sakurawars5.ini` for this run (keys: [options.md](options.md), "Where the settings are kept"); repeatable. Like the three options above it does not change the file |
| `--lang N` | system language the game is told (the Wii's setting; default 1 = English) |
| `--log FILE\|off` | the log file (default `sakurawars5.log` next to `sakurawars5.ini`, else in `logs` of the per-user folder; the previous run's is kept as `sakurawars5.1.log`). `off`: none. [options.md](options.md), "Log file" |
| `--text-test PNG` | also save the start-up check's text test card (Original / Sharp / Outline) as PNG ([options.md](options.md), "Start-up check of the text edges") |
| `-h`, `--help` | print the option summary |
| `--null` | dev: Dawn's Null backend, nothing is drawn (a window system is still needed; no hotkeys, no screenshots) |
| `--fast` | dev: no frame limiter |
| `--fast-from F[:HZ]` | dev: from frame F on, run at HZ frames per second (omitted or 0: no limiter) |
| `--frames N` | dev: exit after N presented frames (waits for pending screenshots) |
| `--screenshot F:PATH` | dev: save presented frame F as a PNG; repeatable |
| `--screenshot-every N:DIR[:FROM]` | dev: save `DIR/frame_NNNNN.png` every N frames, from frame FROM on |
| `--input F:BUTTONS[:LEN]` | dev: hold Wii Remote buttons from frame F for LEN frames (default 6). BUTTONS: names `a b 1 2 plus minus home up down left right z c` joined with `+`, or a hex mask (`0x...`); repeatable |
| `--input-every F:N:BUTTONS[:LEN]` | dev: from frame F, hold BUTTONS for LEN frames every N frames; repeatable |
| `--key F:NAME[:LEN]` | dev: press keyboard key NAME (SDL scancode name; `alt+NAME` holds Alt) from frame F for LEN frames (default 6); repeatable. Cannot drive X (= B), which is read from the keyboard state: use `--input F:b` |
| `--mouse F:X,Y[:down\|up\|click]` | dev: mouse event at window position X,Y at frame F (without an action: move only); repeatable |
| `--resize F:WxH` | dev: resize the window at frame F |
| `--save-test pause\|exit[:N]` | dev: opens the PC settings while the game writes its N-th save of the run (default 1: the creation of the save file at the first boot), then closes them after 3 s (`pause`) or exits the game from there (`exit`) |
| `--exec F:COMMAND` | dev: run a shell command at frame F and wait for it. Used to capture the window from outside (`import -window ...`): unlike `--screenshot`, such a capture shows the PC settings screen, which is drawn over the game's picture |
| `--sequence N` | dev: New Game starts game sequence N (2001.. = battles) instead of 1010 |
| `--autostart [HZ]` | dev: goes through the title without scheduled input (New Game; with a save present, Load Game slot 1), then runs at HZ frames per second if given |
| `--autobattle` | dev: plays battles and presses A through story text, choices, maps and the other input screens (input only) |
| `--autobattle-until F` | dev: `--autobattle` stops feeding input from frame F |
| `--autobattle-quiet F:N` | dev: no automatic A presses in frames F to F+N |
| `--autobattle-until-myturn` | dev: `--autobattle` stops when a player unit is first in control. Frame numbers of 1000000 and more in `--input`, `--key`, `--frames` and the FROM of `--screenshot-every` then count from that frame |
| `--god` | dev cheat: player units take no damage (F5) |
| `--attack MULT` | dev cheat: damage dealt by player units is multiplied by MULT (F6: x10) |
| `--win-battle [TURN]` | dev cheat: destroys the enemy units of the current area one by one, with TURN only from that turn of the stage on (F9; see above) |

`sakurawars5.ini` (working directory, then next to the executable; `--config FILE` names another): `data=DIR`,
`backend=auto|vulkan|d3d12|d3d11` (the graphics backend; also a row of the PC settings; `backend_auto_avoid=` is
written by the game), the lines the installer writes about the installed data (`data_version=`,
`overlay=`), and the PC settings (`fullscreen`, `window`, `render_scale`, `lighting`, `text_edges`, `vsync`,
`volume_master`, `volume_voice`, `volume_music`, `volume_sfx`, `volume_movie`, `stick_deadzone`, `map_walk`, `game_version`,
`window_pos`), which the
game writes itself when they are changed in the PC settings screen. Keys, values and precedence: [options.md](options.md).

### Hotkeys

| Key | Effect |
|---|---|
| F1, Backspace (HOME) | PC settings open / close (Esc also closes) |
| F11, Alt+Enter | window / fullscreen |
| F5 | dev cheat: god mode on/off |
| F6 | dev cheat: attack x10 on/off |
| F7 | fast-forward (4x) on/off |
| F8 | screenshot `sakurawars5_NNN.png` in the current directory (the game's picture, without the PC settings screen) |
| F9 | dev cheat: win the battle on/off |

Linux only, dev: sending the process `SIGUSR1` dumps the GX state of the next two presented frames (as
`SWV_DUMP_PRIMS`), with their pictures as `dump_NNNNN.png` in the `--screenshot-every` directory.

### Environment variables

| Variable | Effect |
|---|---|
| `SWV_DATA=DIR` | data root (see `--data`) |
| `SWV_SAVE_DIR=DIR` | save folder (see `--save`) |
| `SWV_USER_DIR=DIR` | per-user folder (see `--user-dir`) |
| `SWV_BACKEND=auto\|vulkan\|d3d12\|d3d11\|null` | graphics backend for this run (as `--set backend=`; the setting is `backend=` in `sakurawars5.ini` and the PC settings row "Graphics backend"). Default: Windows Vulkan, else Direct3D 12, else Direct3D 11; Linux Vulkan. A named backend is tried first, the others follow. [options.md](options.md), "Graphics backend" |
| `SWV_BACKEND_TEST_FAIL=vulkan,d3d12` | test: those backends are refused as if they had no usable adapter (the next one of the order is tried) |
| `SWV_BACKEND_TEST_LOST=F` | test: Dawn loses the device at frame F (the path of a driver reset: `backend_auto_avoid=`, message, exit status 4) |
| `SWV_RENDER_SCALE=N` | internal resolution N x 640x480 (1 = native; 0 = the window's own size). Default: the smallest multiple that covers the picture in the window, at most 6. Overrides `render_scale=` of the ini for the run. `docs/deviations/README.md` entry 2 |
| `SWV_LIGHTING=wii` | lighting as on the Wii (`corrected`, the default: soft glow edges and the PS2's glare of the main menu). Overrides `lighting=`. `docs/deviations/README.md` entries 1 and 14. Its older name `SWV_SOFT_ADDITIVE=0` / `1` still works (`SWV_LIGHTING` wins) |
| `SWV_PS2_GLARE=menu` | dev, with Lighting: Corrected: the PS2's glare of glare mode 0 only on the main menu, the one scene that was compared with the PS2 (default: in every scene whose data asks for it; `docs/deviations/README.md` entry 14) |
| `SWV_TEXT_EDGES=0` | the game's text drawn with the soft edges of the magnified font, as on the Wii (default: above 640x480 sharp edges with a solid outline, `solid`). `SWV_TEXT_EDGES=solid`: sharp edges and a solid outline (the default); `1`: sharp edges with the game's translucent outline. Overrides `text_edges=`. `docs/deviations/README.md` entry 11. Dev: `SWV_TEXT_EDGES=point` draws the font with point sampling instead of sharp edges (a comparison) |
| `SWV_TILE_STITCH=0` | 2D pictures are drawn from the game's own tiles and sprites with their own texture coordinates at every internal resolution (default: above 640x480 the tiles are filtered across their borders, and sprite edges next to another sprite in their atlas are kept inside the sprite). `docs/deviations/README.md` entry 3 |
| `SWV_SPRITE_CLAMP=0` | only the sprite-edge part of the above off (the picture tiles stay stitched) |
| `SWV_GAME_VERSION=us\|undub` | as `--game-version` |
| `SWV_MAP_WALK=free\|original` | map walking on the free-movement maps (default free, 360 degrees; `original` = the Wii's snapping walk). Overrides `map_walk=` of the ini. `docs/deviations/README.md` entry 12 |
| `SWV_STRAP_SCREEN=1` | show the Wii Remote wrist-strap screen at start-up (the port skips it; deviation 13) |
| `SWV_WPAD_DEVICE=core\|nunchuk\|classic` | force the emulated device (default: Wii Remote + Nunchuk) |
| `SWV_LANGUAGE=N` | system language the game is told (default 1 = English); `--lang N` is the same |
| `SWV_SOUND_MODE=N` | system sound setting the game is told (0 mono, 1 stereo, 2 surround; default 1) |
| `SWV_LOG=FILE\|off` | as `--log` |
| `SWV_TEXT_TEST=PNG\|off` | as `--text-test`; `off` skips the start-up check of the sharp text edges (Sharp is then used unchecked) |
| `SWV_PSO_WAIT=MS` | how long per frame draws may wait for render pipelines that are still compiling (default 1000; `0` = do not wait: such draws are skipped, as before session 22). `docs/gfx_bridge.md`, "Pipelines and caches" |
| `SWV_PSO_THREADS=N` | pipeline compile threads (default half the processors, 1 to 4) |
| `AURORA_DUMP_WGSL=DIR` | dev: every shader aurora generates is written to `DIR/gx_HASH.wgsl` (`gx_HASH_edgesN.wgsl` for text-edge shaders), for offline translation with Tint (`docs/gfx_bridge.md`) |
| `SWV_NO_DIALOG=1` | Windows: no message box when the game data is not found or no graphics backend works (scripted runs) |
| `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` | SDL's own: gamepad input also while the window has no focus |
| `SWV_TRACE=gx,input,audio,pso` | dev: trace channels on the terminal (`all` = every channel): `gx` a draw summary every 120 frames, every build / refresh of stitched picture tiles, every piece of a picture drawn without a stitched copy (`stitch fallback`) and the sprite-edge counts (with the check that no stitched copy is drawn in 3D), `input` every change of the emulated remote, `audio` the output peak level per second, `pso` one line per frame in which render pipelines were compiled, missed, waited for or skipped |
| `SWV_OSREPORT=0` | dev: drop the game's own log output (`OSReport`) |
| `SWV_OS_VERBOSE=1` | dev: also log the SDK library version strings the game registers |
| `SWV_DVD_LOG=1` | dev: log every file access through the DVD API |
| `SWV_SND_LOG=0` | dev: drop the sound layer's log lines |
| `SWV_CRI_LOG=1` | dev: log every stream the game starts with the volume group of its player (`ADXT start (voice player): ...`, `(music player)`, `movie start`), the file behind each AFS partition, and every file taken from the other game version's folder (`from the overlay: ...`) |
| `SWV_SCRIPT_LOG=1` | dev: the game's own script log channel (outermost script level only) |
| `SWV_DUMP_PRIMS=N` or `N-M` | dev: log every GX primitive, texture and state call of presented frame N (frames N to M) |
| `SWV_DUMP_TEX=DIR` | dev: with a frame dump, also write the raw texel and palette data of the textures used to DIR |
| `SWV_DUMP_VERTS=1` | dev: with a frame dump, also log every vertex of each immediate primitive (`[primv]`) and who drew it (`[primbt]`, return addresses); input of `tools/dev_runs/gxsurvey.py` |
| `SWV_SPRITE_CLAMP_TEST=MIN,RATIO[,alt]` | dev: thresholds of the sprite-edge test (default 10,2.5); `alt`: only in every second frame, to compare the two frames of a dump (`docs/gfx_bridge.md`, "Textures: sprite edges") |
| `SWV_DUMP_STATE=NAME:K[:CHARA[:TIMES[:FROM]]]` | dev, with `--autobattle`: when a unit has been in battle state NAME for K frames, dump two frames as `SWV_DUMP_PRIMS` does |
| `SWV_MEM_NO_EARLY_MAP=1` | dev: do not reserve the Wii address ranges before the C++ initialisers (they are then mapped at the start of `main`) |
| `SWV_AUTO_TITLE=N` | dev, with `--autostart`: main menu item N (0 New Game, 1 Load Game, 2 Continue, 3 Option, 4 The Free & Easy Day); `hold`: stays on the main menu without input (comparisons of the menu itself) |
| `SWV_AUTO_SAVE=1` | dev, with `--autobattle`: save at every intermission menu |
| `SWV_AUTO_CHOICE=N` | dev, with `--autobattle`: story choices start at row N |
| `SWV_AUTO_OBJECT=CHAR`, `SWV_AUTO_GOAL=X,Z` | dev, with `--autobattle`: objective missions (see above) |
| `SWV_AUTO_PRIORITY=CHAR[,CHAR...]` | dev, with `--autobattle`: enemies of these character ids are attacked first (2010: `10023`, the bombs that walk to the engines) |
| `SWV_AUTO_SLIPS=keys` | dev, with `--autobattle`: stick LIPS are played with keyboard events (W A S D for the left dial, arrow keys for the right one) instead of the injected stick and D-pad |
| `SWV_SLIPS_SELFTEST=1` | dev, with `--autobattle`: at start, runs the game's stick-LIPS gesture recognizer over its 32 gestures with analog, 8-way and 4-way input and prints which complete |
| `SWV_AUTO_CAM=X,Y,Z` | dev, with `--autobattle`: where the Cameratron viewfinder is aimed (default -900,500) |
| `SWV_AUTO_CAM_DUMP=N` | dev: frame dump of the N frames after each automatic Cameratron shot |
| `SWV_AUTO_AMV_SHOTS=N[:EVERY]` | dev: screenshots of the first N frames of each automatic walk on the free-movement map |
| `SWV_WALK_PROBE=log\|inject\|vpad` | dev: on the free-movement map, logs the host and the stick as the game reads it every frame (`[walk] f ...`) and replaces the autoplay's input there; `inject` plays a stick schedule (`SWV_WALK_ANGLES`, `SWV_WALK_RADII`, `SWV_WALK_HOLD`; or `SWV_WALK_CIRCLE=FRAMES[:R[:SHOTEVERY]]`: two full turns of the stick, with a screenshot burst; `SWV_WALK_TOGGLE=1` flips "Map walking" between them) through the dev stick injection, `vpad` the same schedule on an SDL virtual gamepad inside the process (the real gamepad path; run with `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1` and `SDL_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT=0x1209/0x5753`), `log` injects nothing (session 19, "walk") |
| `SWV_AUTO_GRID=1`, `SWV_AUTO_VERBOSE=1`, `SWV_AUTO_ADV_DEBUG=1` | dev: more autoplay output (path grid as text; unit state every 6 frames; waiting story units) |

`SWV_DATA_ROOT` and `SWV_DISC_ROOT` are read by the platform libraries only when nothing set their data root,
which is the case in the test programs under `tools/`; the game sets both from the data root above.
The installer has one of its own, `SWV_INSTALL_DUMP_DOL=FILE` (`docs/installer.md`).
