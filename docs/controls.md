# Controls (PC port, default bindings)

The bridge (`platform/gfx/src/input.cpp`) always reports a **Wii Remote with a Nunchuk** to the game. Keyboard,
mouse and an SDL gamepad feed the same emulated remote, so all three work at the same time and a gamepad can be
connected or removed while the game runs.

At startup, and whenever a gamepad is connected or removed, the terminal shows what was found:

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
| Backspace | HOME | | |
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
| Left stick | Nunchuk stick | move | (LIPS analog) |
| D-pad | D-pad | wheel / target | menu cursor |
| Left trigger | Z | guard | |
| Left shoulder (LB) | C | yell | |
| Back / View | − (Minus) | ARMS turn menu (End Turn) | |
| Start / Menu | + (Plus) | system menu | system menu |
| Guide | HOME | | |
| X (West) / Y (North) | 1 / 2 | | |
| Right stick | moves the pointer (IR) | | |
| Right stick click | pointer back to the centre | | |
| Left stick click | shake (remote) | | |
| Right shoulder (RB) | shake (Nunchuk) | | |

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

Hotkeys while playing:

| Key | Effect |
|---|---|
| F5 | god mode on/off: player units take no damage in battles |
| F6 | attack x10 on/off: damage dealt by player units to enemies |
| F7 | fast-forward on/off (4x; movies and voices keep real time) |
| F8 | save a screenshot (`sakurawars5_NNN.png` in the current directory; Linux/X11 only) |

Command line: `--god`, `--attack MULT` (same cheats from the start), `--sequence N` (New Game jumps to game
sequence N, e.g. 2001 = first battle), `--autobattle` (plays battles and clicks through text), `--fast`,
`--save DIR` (separate save folder), `--frames N`, `--screenshot F:PATH`. `SWV_TRACE=input` prints every change of
the emulated remote (buttons, Nunchuk stick, pointer), whichever device it came from. `sakurawars5 --help` and the header of
`src/main/main.cpp` list all of them. `SWV_TRACE=gx,input,audio` prints trace channels to the terminal.

The cheats hook the battle damage queue (`swv_dev_damage`, `src/main/dev_cheats.cpp`); each changed hit is
printed as a `[cheat]` line. Damage that does not go through that queue is not covered.
