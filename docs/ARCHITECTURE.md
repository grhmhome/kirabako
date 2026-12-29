# Kirabako — Architecture & Feasibility (Milestone 0)

Status: **accepted baseline, Milestone 0 complete.** Revisit at the start of Milestones 6 (3D) and 9 (Pi hardware).

This document analyses the specification, records the decisions taken, and lists every place where the
specification is unrealistic, ambiguous or self-conflicting together with the correction adopted.

---

## 1. Summary of key decisions

| Area | Decision | Why |
|---|---|---|
| Rendering core | **CPU rasteriser into an 8-bit indexed 240×240 framebuffer** (57,600 bytes). Every 2D *and* 3D path writes palette *indices* (0–4) or the transparent marker, never RGB. | Makes the five-colour rule a structural property instead of a convention. Bit-identical output on macOS and the Pi. 240×240 is small enough for a Cortex-A53 to rasterise 2D at 60 FPS and modest 3D at 30 FPS. |
| GPU usage | GPU is used only to **present** — upload the already-resolved 240×240 image and scale it with nearest-neighbour. Via SDL2's renderer: Metal on macOS, OpenGL ES 2.0 (Mesa VC4) on the Pi through KMSDRM. | Avoids GLES2-vs-desktop-GL divergence, avoids Apple's deprecated OpenGL, and removes every route by which filtering/blending could create a sixth colour. |
| Colour resolution | One function (`kb_resolve_argb`) converts indices → RGB through a 256-entry LUT built from the 5-entry palette, the display map (cycling) and the backdrop. Invalid indices resolve to the backdrop and are counted as violations. | Single choke point = single thing to test. Even a native game that scribbles raw bytes into the framebuffer cannot produce a sixth colour. |
| Platform layer | `kb_hal` vtable: `sdl2` backend (macOS, Linux/Pi) and `headless` backend (tests, CI, screenshots). Future: `kmsdrm-direct`, `spi-lcd` (ST7789 240×240). | Game/engine code never includes SDL or Pi headers. |
| Language / build | C11, CMake ≥ 3.16, warnings-as-errors in CI. | Spec requirement; widely supported toolchains on macOS (Apple clang) and Raspberry Pi OS (gcc). |
| Scripting | Lua 5.4, vendored, sandboxed (no `io`, `os`, `package`, `debug`, `load` of bytecode), custom allocator memory cap, instruction-count hook. | Milestone 5. |
| Native games | Built as a **shared library** (`.dylib` on macOS, `.so` on Linux) exposing a fixed C ABI, loaded into the console's own process. (The plan was a separate `kirabako-runtime` process; it was not built.) | Same game source runs in simulator and on hardware. A crash in a native game does end the console program: on a console it is started again and names the game; in the simulator it closes. |
| Target OS image | **Raspberry Pi OS Lite 64-bit (Debian 13 "Trixie")**, booting to a systemd service that runs `kirabako-os` on KMS/DRM — no X11/Wayland. | Pi 3B is ARMv8; 64-bit Lite is the best-supported route. ARM32 stays optional. |

---

## 2. Raspberry Pi 3B graphics feasibility

Findings from November 2026, about the GPU. The Pi version that runs today draws to the framebuffer and does not use the GPU, so
these are still unverified on a real Pi:

* The Pi 3B GPU is VideoCore IV. The current driver is Mesa **VC4** over the `vc4-kms-v3d` kernel driver. It exposes **OpenGL ES 2.0 and OpenGL 2.1**. A Pi 3B+ user on Trixie reports *"OpenGL ES 2.0 Mesa 25.0.7"*. The old closed Broadcom userland GL (`/opt/vc`, dispmanx) is gone and must not be used.
* VC4/GLES2 has **no 32-bit index buffers** (`GL_UNSIGNED_INT`). Any future GPU mesh path needs 16-bit indices → meshes are split at 65,535 vertices.
* SDL2's **KMSDRM** video driver runs without X11, and SDL's docs still describe the Pi 3 as working well. SDL's renderer uses GLES2 underneath. That is all Kirabako needs: one streaming texture and a nearest-neighbour scaled copy.
* Risk: there is an open report of a `vc4-kms-v3d` reboot loop on Pi 3B+ with a **32-bit** Trixie Lite on an `rpi-update` 6.18 kernel. This is a further reason to make ARM64 primary and keep ARM32 optional.
* Rendering on the CPU means the GPU workload is trivial. That removes the main uncertainty the spec flagged ("investigate driver compatibility before committing to the final backend").

**Correction to spec §7.4 ("Initial graphics backend: OpenGL ES 2.0").** OpenGL ES 2.0 is kept, but only as the Pi *presentation* backend (through SDL2). The 3D renderer is a software rasteriser behind the abstract `renderer3d` interface. Why:
1. Five-colour enforcement through GLES2 would need quantisation shaders. Those depend on driver precision, and VC4 has limited precision and limited render-target formats (no R8 targets in core GLES2). The result could not be guaranteed identical between the Mac and the Pi.
2. Apple deprecated OpenGL in 2018. A GL-based simulator renderer would be a second, divergent engine. The spec explicitly forbids that (§9.3).
3. At 240×240 the CPU cost is acceptable: ~57k pixels per frame. The teapot (~1–6k triangles) is within the A53's budget at 30 FPS, to be measured in M6/M9.

The interface still allows a GPU 3D backend later. That backend would rasterise into an RGBA target, encode the index in the red channel (`index*50`) and read it back. It would only be adopted if profiling on hardware shows it is needed, and it would have to pass the same palette tests.

---

## 3. The five-colour pipeline

```
 game / OS code
   │  kb_pset / kb_line / kb_rectfill / kb_blit / kb_text / kb3d_draw / kb3d_billboard ...
   ▼
 draw-state:  clip → camera → draw-remap (5-entry) → fill pattern (4×4, Bayer helpers)
   │  colour argument validated: 0..4 or KB_TRANSPARENT, else rejected + logged
   ▼
 kb_surface (uint8 indices, 0..4, 0xFF = transparent)   ← sprites, tilemaps, offscreen layers
   │  kb_blit*: copies indices only — nearest-neighbour sampling, transparent texels skipped
   ▼
 console framebuffer  240×240 uint8                      ← the "real" console screen
   │  kb_resolve_argb():  idx → (transparent? backdrop) → display map (cycling) → palette RGB
   ▼
 240×240 ARGB  — provably ≤ 5 unique opaque RGB values
   │  HAL present: nearest-neighbour / integer scale, optional scanlines/CRT (host-only)
   ▼
 window / HDMI
```

Rules that follow from this design:

* **Transparency** is a pixel state (`0xFF`) in surfaces. In the final framebuffer a transparent pixel shows the **backdrop** palette slot, so the displayed image is still ≤ 5 colours. Transparency never consumes a palette slot.
* **No alpha blending of RGB.** "Translucency" effects are done with fill patterns or dithering. Those alternate between existing indices, never mixing RGB.
* **Lighting / shading (M6)**: intensity is quantised into a *shade ramp*. Built-in themes are ordered dark → light (a test enforces this), so ramp = palette order. Fractional intensity uses 4×4 ordered (Bayer) dithering between two adjacent indices. A textured surface uses `shade_lut[level][texel_index] → index`. Every output is still an index.
  *As implemented (2026-11-26, `engine/renderer3d/kb_3d.c`):* a material shades either along a ramp `[ramp_lo, ramp_hi]`
  (`index = floor(lo + I·(hi−lo) + bayer)`) or, when textured, by darkening the texel by whole palette steps
  (`texel − floor((1−I)·tex_steps + bayer)`, clamped at `ramp_lo`). This is computed per pixel rather than through a table; a LUT
  remains an option if the Pi profile asks for it. The pipeline: model·view·projection → trivial reject → near-plane clipping
  in clip space → screen space → back-face cull (counter-clockwise = front) → edge-function rasteriser with the top-left rule,
  z-buffer (NDC depth), perspective-correct u/w, v/w and intensity/w, distance fog from 1/w. Billboards share the z-buffer.
* **Image import (M8 tools)**: quantise to the nearest of 5 palette entries in perceptual space (optionally with ordered/Floyd–Steinberg dithering), and emit `.kbi` indexed images. The runtime never loads 24-bit images into the framebuffer.
* **Palette cycling / animation**: cycling rotates a 5-entry display map. Palette animation replaces entries or interpolates between two palettes. In every case the frame has exactly 5 slots → ≤ 5 unique colours.
* **Presentation effects** (scanlines, CRT) are drawn by the HAL at host resolution, *after* validation. They can create extra host-pixel colours, but they never touch the console framebuffer. Validation, screenshots and tests all use the console framebuffer. *(Spec §3 says CRT effects must not add colours "into the simulated console framebuffer" — satisfied; it is physically impossible for a scanline overlay on a real monitor not to create blended host pixels, so we document this distinction instead of pretending otherwise.)*

Validation layers:
1. **API guard**: every draw call validates its colour argument and records rejects by source (`pset`, `line`, `blit`, `text`, …).
2. **Resolve guard**: invalid bytes in the framebuffer (e.g. written by a native game through the raw pointer) are counted and shown as backdrop.
3. **Frame validator**: counts unique opaque RGB in the resolved frame, per-index histogram, transparent count, invalid count. It runs in tests, in developer mode every frame, and on demand in the simulator.

---

### 3b. Handheld backend (added 2026-11-26)

`kb_hal_linuxdev` (`engine/hal/hal_linuxdev.c`) presents frames by writing the resolved console picture straight
into the Linux framebuffer, scaled by whole pixels (720 × 720 = 3× on the RG CubeXX), with page flipping and
vsync when the driver supports them. The text console is switched to graphics mode while it runs. Pads come
from evdev (`/dev/input/event*`, rescanned for hot-plug), mapped by a table chosen from the device name or its
bus (`kb_handheld.h`; the Anbernic H700 table uses the codes KNULLI's own controller config lists). Devices
are never grabbed, so the base system keeps the power, volume and brightness keys. Sound goes to ALSA's
"default" device through `libasound`, loaded at run time so the binary has no hard dependency on it. The
pixel conversion and the mapping are portable C and unit-tested on every host; only the ioctls are Linux-only.

Device services (battery, brightness, sleep, power, Wi-Fi status, hand-over to the base system's menu) are in
`kb_device.h`, configured by the launcher through environment variables, so the same binary works on any
Linux base that offers sysfs and a few commands.

## 4. macOS vs ARM Linux

* The same C sources compile three ways: macOS arm64 (Apple clang + SDL2 from Homebrew), Linux arm64 (gcc + distro SDL2), and Linux armhf (optional).
* **Binaries are never shared** between targets. A cartridge can carry several native builds: `game/macos-arm64/libgame.dylib`, `game/linux-arm64/libgame.so`, `game/linux-armhf/libgame.so`. The manifest lists the architectures it ships. Lua cartridges are architecture-independent.
* Architecture-specific code is confined to `engine/hal/` and (later) `os/platform/`.
* QEMU (`qemu-aarch64` user-mode, or a full `qemu-system-aarch64` Pi image) is documented as an optional way to smoke-test Linux ARM64 binaries on the Mac. It is never required. Normal development is native macOS builds.
* Homebrew's `sdl2` may be the SDL2 API implemented on top of SDL3 (`sdl2-compat`). Kirabako only uses long-stable SDL2 API, so either works.

---

## 5. Cartridge format (implemented in Milestone 4)

```
MY_GAME.kbcart/            (directory, or a .kbc zip archive in the simulator)
  manifest.json            ≤ 16 KiB, strict schema
  icon.kbi                 32×32 indexed icon (SDK converts PNG → kwi at pack time)
  game/main.lua            (runtime "lua")
  game/linux-arm64/libgame.so, game/macos-arm64/libgame.dylib   (runtime "native")
  assets/sprites|maps|audio|models/
  metadata/                screenshots, licence, signature
```

Manifest (draft):
```json
{
  "kirabako_manifest": 1,
  "id": "com.example.mygame",
  "name": "My Game",
  "developer": "Example",
  "version": "1.0.0",
  "description": "…",
  "type": "game",                        // game | application | demo | utility
  "runtime": "lua",                      // lua | native
  "entry": "game/main.lua",
  "architectures": ["any"],              // or ["linux-arm64","macos-arm64"]
  "engine_version": ">=0.1",
  "palette": ["#2b0f14","#8e1b2b","#e8344e","#7fbf4d","#ffe9ec"],
  "controller": {"required": ["A","B","START"]},
  "audio": {"channels": 4},
  "artwork": {"icon": "icon.kbi"}
}
```
Installed software and cartridges use the same manifest. `kirabako-pack` (M8) validates and produces cartridges.

## 6. Security model for cartridges

Cartridges are **untrusted input**.

| Threat | Mitigation |
|---|---|
| Auto-run on insert | Scan only. Launching always needs an explicit A-press confirmation dialog. |
| Malicious filesystem / mount options | Mount read-only with `ro,nosuid,nodev,noexec`, allowed fs types `vfat`, `exfat`, `ext4` only. Mounting is done by a tiny privileged helper (`kirabako-mountd`, or udisks2 via polkit). The OS UI itself runs unprivileged. |
| Malformed manifest | Custom bounded JSON parser: size cap, depth cap, no recursion blow-up, strict schema. Fuzzed in CI. |
| Path traversal | Every manifest path is normalised; `..`, absolute paths, backslashes, NUL bytes and symlinks escaping the cartridge root are rejected (`openat` + `O_NOFOLLOW` walk). |
| Malicious images/audio | Runtime formats are simple (`.kbi`, WAV PCM, OGG via stb_vorbis) with bounds-checked loaders and size caps. PNG decoding happens only in SDK tools on the developer's machine. |
| Shell scripts / commands | No field is ever passed to a shell. There is no `exec` of arbitrary files. |
| Native code | **Not sandboxed by default — and we say so.** `noexec` mounts mean a native `.so` is copied to an internal staging directory after validation (ELF header, machine type, `ET_DYN`, size cap, every part present). It starts like any cartridge, after the usual "Play …?", without a warning of its own; developer mode → Cartridges can refuse native software altogether. It runs in the console's own process with the console's rights. Ideas for later, none of them built: a process and user of its own with a seccomp filter, Landlock rules and rlimits; signatures. On macOS the simulator runs native games **unsandboxed**, and the documentation states that plainly. |
| Lua resource abuse | Memory cap via custom allocator, instruction-count hook watchdog, only whitelisted libraries, file access only through the `kw.fs` API rooted in the cartridge (read) and the save dir (write). |
| Removal mid-game | Assets are loaded into RAM at launch, so no file is held open during gameplay. Removal → the runtime receives an event, and the game is asked to save to internal storage and exit. |

---

## 7. Memory & performance budget (Pi 3B, 1 GB)

* Linux + Kirabako OS target < 120 MB resident; with `gpu_mem=64`, ~850 MB is left for the system.
* Per game: a soft cap of 256 MB for Lua (configurable). The framebuffer is 57.6 KB, a 16-bit depth buffer 115 KB, and a 1024×1024 indexed sprite atlas 1 MB.
* Audio: SDL audio callback, 44.1 kHz stereo s16, software mixer with 8–16 channels. Music is streamed from OGG; SFX are decoded PCM.
* Targets (to be **measured** on hardware, not assumed): 60 FPS 2D, 30 FPS 3D demos, < 1 frame input latency in-engine, OS boot to menu < 20 s on stock Lite (optimisation is M9 work).
* Graceful degradation: a fixed 60 Hz update with an accumulator (max 4 catch-up steps), frame skipping on present, and a developer HUD that shows when the budget is exceeded.

---

## 8. Specification issues found & corrections

1. **GLES2 as the 3D renderer** → software rasteriser + GPU presentation (§2).
2. **240×240 on HDMI and other displays**: HDMI has no 240×240 mode. *(Implemented 2026-11-26.)* The console renders at 240×240 and the
   presentation layer puts a **square** picture in the centre of any display, with black borders: `kb_layout_compute()` (one shared, unit-tested
   function). Modes: **pixel-perfect** (largest whole multiple: 3× = 720 on a 1280×720 uConsole, 4× = 960 on 1080p) or **fill** (largest
   square: 1080 on 1080p). Portrait displays get top/bottom borders; rotation is a setting. Displays smaller than 240 shrink the picture
   (flagged). Under KMSDRM (Pi console boot) SDL always runs fullscreen at the display's native mode. A future `spi-lcd` backend for real
   240×240 panels (ST7789) is listed under future backends.
3. **"Final framebuffer contains transparency"**: a displayed pixel must have a colour. Transparency → backdrop slot at resolve time (§3).
4. **CRT/scanline effects vs "no extra colours"**: effects are host-only, after validation (§3).
5. **`noexec` read-only mounts vs native cartridges**: copy-to-staging after validation (§6).
6. **"Sandboxed native apps"**: there is no sandbox, and no separate process. The documentation never claims isolation that does not exist.
7. **Lighting + textures with 5 colours**: shade LUT + ordered dithering (§3); quality expectations are documented in the M6 tutorial.
8. **ARM32**: optional and lower priority, given the vc4 issue on 32-bit Trixie (§2).
9. **Keyboard defaults** in the spec (`A` key → L button, `C` key → C button, Right Shift → Select) are adopted exactly. There are no collisions. They can be remapped via `input.cfg`.
10. **Theme preview "show all five colours" for 18 themes on 240×240**: the preview is a single-theme card with 5 swatches; the list scrolls.
    *(Update 2026-11-25: at the owner's request there are now 36 themes — the 18 spec "Fruit" themes plus 18 non-fruit "Mood" themes — so the chooser groups them by family.)*

---

## 9. Repository layout

```
kirabako/
  CMakeLists.txt, README.md, LICENSE, PROJECT_STATUS.md
  docs/            ARCHITECTURE.md, BUILDING.md, (M8) developer guide & tutorials
  engine/
    include/kirabako/   public C API headers (stable surface)
    core/ palette/ graphics/ input/ debug/ hal/
    (M5) scripting/ filesystem/   renderer3d/ (software 3D, done)
  emulator/        kirabako-sim (desktop simulator front-end)
  os/              (M3) shell UI, library, settings, cartridge manager
  sdk/             (M8) kirabako-new, kirabako-pack, converters, palette editor
  games/           (M7) falling-blocks, maze-chase, dungeon-crawler, teapot-demo
  palettes/        36 built-in themes exported as Lospec-style .hex files
  tests/           CTest suites
  scripts/         build helpers
  .github/workflows/      builds and tests on Mac and Linux
```

## 10. Roadmap

The order the parts were planned and built in. What is done and tried today is in [PROJECT_STATUS.md](../PROJECT_STATUS.md).

| M | Scope | Exit criterion |
|---|---|---|
| 0 | This document | Reviewed decisions & corrections |
| 1 | Repo, CMake, core loop, HAL (SDL2 + headless), indexed framebuffer, palette manager, transparency, cycling, 18 themes, 2D primitives, blits, font, validator, simulator window, tests | Tests prove ≤ 5 colours under fuzzing; sim window shows the palette lab |
| 2 | Simulator: power on/off/restart, scale modes, fullscreen, keyboard & gamepad mapping file, debug overlay, SDL audio backend + mixer | Sim behaves like a basic console |
| 3 | OS shell: 3-tile main menu, library with folders, settings, controller tester, sound settings, 18-theme chooser, persisted config | Functional OS in sim |
| 4 | Manifest parser, cartridge scanner/state machine, virtual SD insert/remove, launch confirm, `kirabako-runtime` process | Insert virtual cartridge → launch game |
| 5 | Sprites/sheets/animation, tilemaps, collision, particles, scenes, audio API, Lua 5.4 runtime + C API freeze v1 | 2D framework + examples |
| 6 | Software 3D: meshes, cameras, depth, culling, lighting, shade LUT, textures, teapot | Teapot demo at target FPS (sim) |
| 7 | Falling blocks, maze chase, dungeon crawler | Three playable games |
| 8 | SDK: project generator, packer, converters, palette editor, docs & tutorials | Build a game without touching engine source |
| 9 | Pi 3B, in stages: (1) installer bundle on Raspberry Pi OS Lite 64-bit — systemd service on tty1, framebuffer through KMS's fbdev emulation (the handheld backend), udev/mount helper for USB card readers, ALSA, controllers, `kirabako --bench`; (2) fixes and speed work from the first real run, direct KMS/DRM with vsync if needed, boot time; (3) a ready-to-flash image | Runs on physical Pi 3B (hardware-tested) |
| 10 | **Kirabako Studio**, core: a no-code game maker on the engine (desktop app). Palette, sprite, tile set, map/screen and object editors; visual events with optional Lua; example Lua scripts and projects for learning; dialogue and menus; sound-effect designer, WAV/OGG import; play in editor; export to cartridge/`.kbx`; templates. Plan: [Kirabako Studio](../studio/README.md) | A non-coder makes a platformer and a top-down adventure and runs them on the console |
| 11 | **Kirabako Studio**, professional: piano-roll music editor with wave and PCM-sample instruments + engine song player, MP3/FLAC import, model importer and 3D map editor, particles, cutscene timeline, HUD editor, saves, Lua editor and eject to code, performance meter, standalone exports, localisation | A Comet Circuit-class 3D game and a music-driven game made entirely in the Studio |
