# Contributing

Bug reports, test results from other systems and fixes are welcome. Please open an issue or a merge request at
<https://gitlab.com/johnny-d-cat-group/sakura-wars-v-pc-port>.

## Reporting a problem

Attach `sakurawars5.log` from the installation folder (and `sakurawars5.1.log` if the problem was in the run
before), `install.log` for installation problems, and say which system (Windows version or Linux distribution) and
GPU you use and what you did. Reports from hardware and systems nobody has tried yet are useful even when
everything works: see "Status" in the [README](README.md).

## No game files, no key

Never commit or attach anything of the game: no disc image, no `main.dol`, no extracted file, no screenshot that
shows game art (unless it documents a deviation and the maintainer agrees), no save file, and never the Wii common
key. Before pushing, run:

```sh
python3 installer/keyscan.py tree     # the Wii common key must not be found
python3 installer/tests/selftest.py   # the installer's own tests
```

`installer/package.py` refuses to build a package that contains game data, compiled game code, the key, or a path
of your home directory.

## Building

See "Building from source" in the [README](README.md), [docs/aurora_build.md](docs/aurora_build.md) (Linux) and
[docs/windows_build.md](docs/windows_build.md) (Windows, cross-compiled from Linux). The game code comes from the
decompilation's `pc-port` branch, checked out next to this repository.

## Changes to the game code

Game code is changed in the decompilation repository
([sakura-wars-v-decomp](https://gitlab.com/johnny-d-cat-group/sakura-wars-v-decomp)), on its `pc-port` branch,
never by patching it from this repository. Every change there is guarded by `TARGET_PC` (directly or through the
macros in its `include/common.h`), so the Wii build stays byte-identical: its `ninja` must still end with
`build/SAKENS/main.dol: OK`. The rules and macros: `docs/pc_port.md` on that branch. A release uses the
decompilation commit pinned in `installer/pins.py`.

After a change to the game code or its compile flags, run the check tools of [tools/README.md](tools/README.md)
("Checks"); they are expected to report nothing.

## Deviations from the Wii

The port aims to behave like the Wii release. A change that makes it behave differently on purpose needs an entry
in [docs/deviations/README.md](docs/deviations/README.md), with a way to get the original behaviour back where
possible. A new option or environment variable goes into [docs/controls.md](docs/controls.md) (and, for a setting,
[docs/options.md](docs/options.md)).

## Licence

Contributions are accepted under the repository's licence, [CC0 1.0 Universal](LICENSE).
