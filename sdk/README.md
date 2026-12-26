# sdk/ — making cartridges

| Path | What |
|---|---|
| `template/` | A minimal **Lua** cartridge (manifest, `game/main.lua`, icon). |
| `template-3d/` | A **Lua + 3D** cartridge: a rover on a chequered floor collecting gems (`kb.d3`, materials, fog). |
| `native-template/` | A **native C** cartridge with a Makefile (not sandboxed; see its README). |

Start a new cartridge from one of them with `kirabako-new` (it fills in the id, name, developer and palette):

```sh
./build/kirabako-new my-game                            # Lua
./build/kirabako-new --template 3d --name "Rover Rally" rover-rally
./build/kirabako-new --template native my-demo
```

Other tools (built with the rest of the project):

```sh
./build/kirabako-run --watch my-game            # play a cartridge folder or .kbx; again whenever a file is saved
./build/kirabako-pack check my-game             # validate the manifest and decode every asset
./build/kirabako-pack pack my-game my-game.kbx  # and unpack: a .kbx as a folder again
./build/kirabako-sim --card my-game             # put it in the simulator's SD card slot
./build/kirabako-convert image art.png out.png --palette manifest.json --dither ordered
./build/kirabako-convert sheet sprites.png --cell 16x16 walk1.png walk2.png
./build/kirabako-convert tiled level.json level.csv
./build/kirabako-convert audio jump.wav jump-small.wav --rate 22050 --mono
```

The whole workflow is in the **[SDK guide](../docs/SDK_GUIDE.md)**.

Reference: [docs/CARTRIDGES.md](../docs/CARTRIDGES.md) (format, SD cards, installing) and
[docs/LUA_API.md](../docs/LUA_API.md) (everything `kb.*` can do); on one page: [docs/CHEATSHEET.md](../docs/CHEATSHEET.md). The full example is
[games/cartridges/lantern-hop](../games/cartridges/lantern-hop).

Palettes are designed on the console itself with **Palette Studio** (Library → Applications).
