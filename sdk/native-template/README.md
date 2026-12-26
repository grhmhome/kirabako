# Native cartridge template

A cartridge written in C and compiled for one machine. `kirabako-new --template native my-game` copies it. Everything is
done from this folder:

```sh
make                      # bin/game-macos-arm64.dylib on an Apple Silicon Mac, bin/game-linux-x86_64.so on a PC...
make run                  # plays it
make CC=aarch64-linux-gnu-gcc TARGET=linux-arm64     # for the RG CubeXX, the Pi and the handheld, from Linux
make CC=x86_64-w64-mingw32-gcc TARGET=windows-x86_64 # for Windows, from Linux or a Mac (brew install mingw-w64)
make kbx                  # native-template.kbx with every library built so far
```

`src/game.c` only includes `kirabako/kb_native.h` and calls the console through the `kb_native_api` table passed to
`kirabako_native_start`; it does not link against the engine. List one library per target in `manifest.json`.
Every function in the table is on one page in Kirabako's `docs/CHEATSHEET.md`.

**Native code is not sandboxed.** Consoles run it out of the box like a Lua cartridge, so only share it with people who
trust you (they can turn native software off in developer mode → Cartridges, or with `--no-native` /
`KIRABAKO_ALLOW_NATIVE=0`); see *Native cartridges* in Kirabako's `docs/CARTRIDGES.md`. For most games Lua is the better
choice.
