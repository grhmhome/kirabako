# Status

_December 2026. Engine 0.1.0._

This page says what exists and where it has been tried. Nothing here claims a device it has not run on.

**Yes**: used for real there. **Tests**: built, and the automated tests pass. **Not yet**: nobody has reported it.

## Platforms

| | Builds | Automated tests | Used for real |
|---|---|---|---|
| Linux x86_64 (gcc, clang) | Yes | Yes, all 46 test programs; most also with address and undefined-behaviour checks | Simulator and Studio |
| Linux arm64 (gcc) | Yes | Yes, the 20 core test programs, with the same golden frames as x86_64 | Yes, on the two devices below |
| macOS arm64 (Apple clang) | Yes | Yes, all 41 test programs, with the same golden frames as Linux | Yes: simulator, Studio and games |
| Windows x86_64 | Yes, cross-compiled | Under Wine, earlier version | Yes; not reported: sound, controllers, SD cards |
| Raspberry Pi 3B | Yes | In an emulator | Yes: HDMI picture and sound, USB pads and card readers, power off. First picture 8.4 s after the kernel starts |
| Anbernic RG CubeXX | Yes | In a virtual machine | Yes: starts straight into Kirabako, first picture 2.3 s after the kernel starts, steady 60 Hz |
| Kirabako handheld (Compute Module 0) | Yes | Drivers and buttons in an emulator | Not built |

## Parts

| | |
|---|---|
| Engine: palette, 2D, 3D, sound, songs, input | Done |
| Simulator with debugger and key rebinding | Done |
| Kirabako OS: library, SD card slot, themes, settings, developer mode | Done |
| Cartridges in Lua and in C | Done |
| Tools: `kirabako-new`, `-run`, `-pack`, `-convert`, `-project` | Done |
| Kirabako Studio: art, maps, 3D maps, sound, songs, events, cutscenes, languages, export | Done; newest parts have had little use by people |
| Four example cartridges, twelve built-in programs | Done; Comet Circuit's handling was tuned by simulated drivers and needs human ones |

## Speed

Measured on the real devices with versions from November and December 2026, before the latest speed work:

| | Raspberry Pi 3B | RG CubeXX |
|---|---|---|
| Comet Circuit | 8.5 ms a frame | not measured |
| Ring Garden | 10.4 ms | 8.7 ms |
| Bunker 9 | 6.1 ms | 5.4 ms |
| Blockfall | not measured | 0.3 ms |

A frame may take 16.7 ms at 60 pictures a second. The engine has since got cheaper: the processor does 15 to 16 % less work in Comet
Circuit and Ring Run (instructions counted on x86_64). The new version has not been timed on the devices.

## Known limits

- C cartridges are not sandboxed.
- The Lua instruction limit counts Lua's own steps. One very long call into C is stopped by the memory limit instead.
- Sound is not guaranteed to be bit-identical between platforms. Pictures are.
- The RG CubeXX has no Wi-Fi, Bluetooth, HDMI or stick lights under Kirabako.
