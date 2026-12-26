# games/ — example cartridges

| Path | What |
|---|---|
| `cartridges/lantern-hop/` | **Lantern Hop**, the example Lua cartridge: a two-level platformer with a sprite sheet, CSV tile maps and collision, particles, WAV sound effects, Ogg Vorbis music, scenes with transitions, a `require`d module and a saved best score. |
| `cartridges/ring-run/` | **Ring Run**, the example 3D cartridge: fly a glider through glowing rings and dodge rocks. OBJ models, built-in shapes, a custom shade table, textured fogged floor, billboards, particles, music and a saved best score. Ten rings in a row mend a shield. Controls: D-pad to steer, A to speed up, START pauses. |
| `cartridges/dewdrop-maze/` | **Dewdrop Maze**, the example maze-chase cartridge: Pip the firefly gathers dewdrops in a night garden while four moths with different habits chase her; a lantern turns the tables. Three mazes, bonus flowers, an extra life at 10,000, pause (START), a saved high score, and an attract mode in which an autopilot plays (path finding). Controls: D-pad; START pauses. |
| `cartridges/comet-circuit/` | **Comet Circuit**, the showcase cartridge: a 3D kart racer. A 1.4 km circuit with hills and banked corners built at start-up from a spline (road, kerbs, embankments and barriers in 30 chunks), six karts made with `kb.new_mesh`, rivals that follow a racing line and brake for corners, drifting that charges a mini-boost, boost pads, kart-to-kart bumps, a three-lap **Grand Prix** and a **Time Trial** against your saved ghost (`string.pack` into `kb.save`), a two-pass renderer (mountains, clouds and sun far away without fog; the track with fog), trees and signs as billboards, particles, a minimap, synthesised engine notes, a DETAIL setting and a performance overlay (SELECT). Controls: A (or Up) drive, B (or Down) brake / reverse, Left/Right steer, R (or L or C) with a direction starts a drift that lasts as long as the button is held, START pause. |
| `tools/make_comet_circuit_assets.py` | Builds Comet Circuit's textures, sprites, icon and music (original; Python 3, ffmpeg with libvorbis for the music). |
| `tools/make_dewdrop_maze_assets.py` | Builds Dewdrop Maze's three mazes (and checks each is symmetric, connected and free of dead ends), the sprite sheet with auto-tiled hedges, and the icon. |
| `tools/make_ring_run_assets.py` | Generates Ring Run's models (`glider.obj`, `rock.obj`), sprites, icon and music (original; Python 3, ffmpeg with libvorbis for the music). |
| `tools/make_lantern_hop_assets.py` | Generates Lantern Hop's pictures, levels and sounds (original; needs Python 3 and, for the music, ffmpeg with libvorbis). |

Play them: `./build/kirabako-run games/cartridges/lantern-hop` (or `ring-run`, `dewdrop-maze`, `comet-circuit`), or
`./build/kirabako-sim --card games/cartridges` and choose **SD CARD → A** (← → picks between them).
Lantern Hop: D-pad to move, A to jump, START pauses.

The twelve built-in titles (Blockfall, Mochi Quest, Deep Delve, Bunker 9, the demos, Palette Studio...) are written in C and live in
`os/apps/`. Milestone 7's three games are **Blockfall** (falling blocks), **Dewdrop Maze** (maze chase) and
**Deep Delve** (dungeon crawler).
