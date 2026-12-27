# Third-party material

| What | Where | Licence / origin |
|---|---|---|
| Utah teapot control-point data (Martin Newell, 1975) | `engine/renderer3d/kb_teapot_data.h` | Numbers as distributed in three.js `examples/jsm/geometries/TeapotGeometry.js` (MIT licence, © three.js authors), itself based on Eric Haines' SPD software. The tessellation code in Kirabako is original. |
| Lua 5.4.7 | `third_party/lua-5.4.7/` (one change, in `lvm.c`, marked "Kirabako": how much a script has run is counted at loops and calls, so the limit for endless loops costs next to nothing; the standalone interpreter, compiler, test files and the io/os/package/debug libraries are left out) | MIT licence, © 1994–2024 Lua.org, PUC-Rio — `third_party/lua-5.4.7/LICENSE.txt` |
| stb_vorbis (Ogg Vorbis decoder) | `third_party/stb_vorbis/stb_vorbis.c` (unmodified) | Public domain or MIT, by Sean Barrett and contributors (licence text at the end of the file) |
| microui (immediate-mode UI toolkit, Kirabako Studio) | `third_party/microui/` (`microui.c`, `microui.h` from commit 0850aba, 2024; changes, marked "Kirabako": `mu_push_command` rounds command sizes up so commands stay aligned and leaves commands out when the list is full instead of stopping the program, the list is larger, a full text box never takes half a character, a row can have 24 cells, text boxes have a cursor, a selection, editing keys and Tab, and popups stay on the screen and scroll) | MIT licence, © 2024 rxi — `third_party/microui/LICENSE` |
| stb_truetype v1.28 (font rasteriser, Kirabako Studio) | `third_party/stb_truetype/stb_truetype.h` (unmodified) | Public domain or MIT, by Sean Barrett and contributors (licence text at the end of the file) |
| dr_mp3 v0.7.5 (MP3 decoder, Kirabako Studio's audio import only; not in games) | `third_party/dr_libs/dr_mp3.h` (unmodified) | Public domain (Unlicense) or MIT No Attribution, by David Reid — `third_party/dr_libs/LICENSE` (copied from the end of the file) |
| dr_flac v0.13.5 (FLAC decoder, Kirabako Studio's audio import only; not in games) | `third_party/dr_libs/dr_flac.h` (unmodified, from the dr_libs repository on 2026-12-04) | Public domain (Unlicense) or MIT No Attribution, by David Reid — `third_party/dr_libs/LICENSE` (the same terms, at the end of the file) |
| jar_xm.h (XM module player, from libxm) and jar_mod.h (MOD player), Kirabako Studio's audio import only; not in games | `third_party/jar/` (unmodified, from raylib's `src/external`) | jar_xm: WTFPL v2 (libxm by Romain Dalmaso and Dan Spencer, repackaged by Joshua Reisenauer); jar_mod: public domain (CC0), Joshua Reisenauer — `third_party/jar/LICENSE` |
| libogg 1.3.5 and libvorbis 1.3.7 (Ogg Vorbis encoder, only in Kirabako Studio, to make a game's long audio small; not in games) | `third_party/xiph/` (the encoder's sources, unmodified; `config_types.h` written for Kirabako in place of configure's) | BSD 3-clause, © 2002–2020 Xiph.org Foundation — `third_party/xiph/ogg/COPYING`, `third_party/xiph/vorbis/COPYING` |
| Test sounds `tests/data/tone.mod`, `tone.xm`, `tone.mp3`, `tone.flac`, `chord.flac` | `tests/data/` | Original, made by `tests/data/make_audio_fixtures.py` (the MP3 and FLAC encoded with ffmpeg) |
| Fira Sans Regular and Medium (Kirabako Studio's interface font; not used in games) | `studio/assets/fonts/` (unmodified) | SIL Open Font License 1.1, © 2012–2015 The Mozilla Foundation and Telefonica S.A. — `studio/assets/fonts/OFL.txt` |
| DejaVu Sans Mono (Kirabako Studio's code font; not used in games) | `studio/assets/fonts/DejaVuSansMono.ttf` (unmodified) | Bitstream Vera / DejaVu free licence (fonts by Bitstream and the DejaVu authors) — `studio/assets/fonts/DejaVu-LICENSE.txt` |
| SDL2 (linked, not included; the Windows programs have 2.30.9 inside them) | system / Homebrew / libsdl.org | zlib licence |
| MinGW-w64 runtime and winpthreads (inside the Windows programs) | the compiler | MIT and similar licences, public domain — `licenses/MinGW-w64.txt` in the Windows download |
| KNULLI firmware for the RG CubeXX (not included) | downloaded by `platform/rg-cubexx/make-sd-image.sh` from KNULLI's GitHub releases | KNULLI / Batocera (free software; see knulli.org). Kirabako's image adds two files to it through KNULLI's overlay mechanism and changes none of KNULLI's files. |
| Boot loader, Linux kernel, C library, alsa-lib, amixer and fsck.fat of KNULLI for the RG CubeXX | not in the repository; in the Kirabako card's image (unchanged, release 20260511), taken from KNULLI's download as platform/rg-cubexx/README.md says | GPL-2.0, GPL-3.0, LGPL-2.1 and others; sources at github.com/knulli-cfw/knulli-linux. Listed in `platform/rg-cubexx/image/card-LICENSES.txt`, which is on every card |
| BusyBox 1.36.1 (in the Kirabako card's image) | built by `platform/rg-cubexx/image/build-image.sh` from github.com/mirror/busybox with `busybox.config` | GPL-2.0 |
| libasound (ALSA) | loaded at run time on Linux handhelds if present | LGPL-2.1, part of the device's system; not linked (the Kirabako card brings KNULLI's copy, see above) |

Everything else in this repository (code, fonts, palettes, characters, levels, sounds) is original to Kirabako and MIT-licensed.
That includes the PNG and zlib decoders (`engine/graphics/kb_image.c`), the JSON parser (`engine/core/kb_json.c`)
the OBJ loader (`engine/renderer3d/kb_obj.c`), the maths library (`engine/core/kb_math.c`),
and the example cartridges: Lantern Hop's art, levels, sound effects and music are generated by
`games/tools/make_lantern_hop_assets.py`, Ring Run's models, sprites and music by `games/tools/make_ring_run_assets.py`, Dewdrop Maze's mazes and sprites by
`games/tools/make_dewdrop_maze_assets.py` (the music is encoded to Ogg Vorbis with ffmpeg/libvorbis at build time
of the assets; neither is shipped). The test sounds in `tests/data/*.ogg` are plain sine tones made with ffmpeg.
