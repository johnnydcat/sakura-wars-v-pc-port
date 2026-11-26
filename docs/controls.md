# Controls (PC port, default bindings)

The bridge (`platform/gfx/src/input.cpp`) reports a Wii Remote to the game:

- **with a Nunchuk** when only a keyboard and mouse are present;
- **with a Classic Controller** when an SDL gamepad is connected;
- `SWV_WPAD_DEVICE=core|nunchuk|classic` forces one.

aurora's default bindings are in `extern/aurora/lib/revolution/wpad/provider.cpp`. The game's button mapping per
device is in `IzPadServer_MapButtons` (decomp `text_8037F9D0.c`).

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

## Gamepad (Wii Remote + Classic Controller)

| SDL gamepad (Xbox layout) | Classic button | Battle (ARMS) |
|---|---|---|
| B / East | a | confirm, lock on, attack |
| A / South | b | dash (game mask 0x200020); also in the yell mask 0x200040 |
| Y / North | **x** | **ARMS turn menu (End Turn)** |
| X / West | y | guard |
| Start | + | system menu |
| Back / Select | − | |
| Guide | HOME | |
| D-pad | D-pad | wheel / target (as for the Remote D-pad; Classic bit mapping not checked) |
| Left stick | left stick | move |
| Right stick | right stick | (not checked) |
| LB / RB | ZL / ZR | (not checked) |
| LT / RT | L / R | (not checked) |

Note: with a gamepad, aurora binds the Classic **a** to the East face button and **b** to South, following Nintendo
placement.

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
`--save DIR` (separate save folder), `--frames N`, `--screenshot F:PATH`. `sakurawars5 --help` and the header of
`src/main/main.cpp` list all of them. `SWV_TRACE=gx,input,audio` prints trace channels to the terminal.

The cheats hook the battle damage queue (`swv_dev_damage`, `src/main/dev_cheats.cpp`); each changed hit is
printed as a `[cheat]` line. Damage that does not go through that queue is not covered.
