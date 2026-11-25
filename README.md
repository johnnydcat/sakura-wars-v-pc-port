# Sakura Wars V — PC port

A native Windows/Linux port of *Sakura Wars: So Long, My Love* (Wii), built from
the matching decompilation and [aurora](https://github.com/encounter/aurora).

**Status:** early bring-up. See [docs/PLAN.md](docs/PLAN.md).

No game data is included; you need your own disc image.

## Build (Linux, 32-bit)

```sh
cmake -B build -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-i686-linux.cmake
cmake --build build
```
