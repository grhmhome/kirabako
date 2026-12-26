# Kirabako on the Anbernic RG CubeXX

The CubeXX's 720 × 720 screen is exactly 3 × Kirabako's 240 × 240, so the console fills it edge to edge with
square pixels and no borders. There are two ways to run it:

| | Starts | On the card |
|---|---|---|
| **The Kirabako card** (`image/`, this page's first half) | straight into Kirabako; nothing else is there | one drive, **KIRABAKO**, with a `Games` and an `Update` folder |
| Kirabako inside KNULLI (`overlay/`, second half) | Kirabako, with KNULLI and its emulators behind it | KNULLI's drives |

# The Kirabako card

Runs on a real RG CubeXX since 24 December 2026: it starts quickly and games run, and updates go in. A few things have only
been tested in a virtual machine so far (see "What has been tested").

## Make the card

1. Flash `kirabako-rg-cubexx.img.gz` with **balenaEtcher** (or Raspberry Pi Imager → *Use custom*) on a card of 2 GB or
   more. Everything on it is erased. macOS may say that it cannot read part of the card: choose *Ignore* or *Eject*.
2. Put it in the **left** slot (TF1) and switch the console on.
3. Set the clock once: Settings → Device → Date and time.

The console's built-in system (on a card that came with it) is not touched: put that card back to use it again.

## Games and updates: drop files on the card

Switch off, put the card in a computer, and a drive called **KIRABAKO** appears.

| Folder | |
|---|---|
| `Games/` | `.kbx` files (or cartridge folders). In the Library at the next start. Delete a file to remove a game; its saves stay. `autostart.txt` with a game's ID starts that game at switch-on. |
| `Palettes/` | Palette files (`.hex`, `.gpl`, `.pal`, `.txt`, `.json`), any colours. They come first in Settings → Theme, together with the palettes saved in Palette Studio; C renames them. |
| `Kirabako/settings.cfg` | All settings, as text that can be changed. **Delete it to go back to the standard settings and colours**, for example when a theme makes the menus impossible to read. |
| `Update/` | a `kirabako-update-VERSION.kbu` file, as it is. Installed at the next start, which says so. |
| `Kirabako/` | settings, saves, `pad.cfg` (other buttons), the installed update. Copy it to back everything up. |
| `kirabako-log.txt` | written about 20 seconds after each start: screen, buttons, sound, battery, kernel messages |

An update is checked before it goes in (SHA-256 of every file); a damaged one is refused and renamed `.bad`. The version
before it is kept: an update that crashes, or that is switched off by force three times before it has run for ten
seconds, is taken out again by itself. The version the card was made with is in the boot image and always remains.

## Buttons

| CubeXX | Kirabako |
|---|---|
| D-pad or left stick, L1/L2, R1/R2, START, SELECT | D-pad, L, R, START, SELECT |
| **Y** / **B** or **X** / **A** (left, middle, right) | **A** / **B** / **C** |
| Volume + / − | volume, shown on the screen, in games too |
| MENU + Volume + / − | brightness |
| MENU held 1 s (or START + SELECT) | back to the home screen |
| Power, short / held 2 s | sleep and wake / off |

Volume and brightness are remembered. Switched on by plugging in the charger, the screen goes dark after a minute if
nothing is pressed. At 10 % and 5 % there is a notice; before the battery gives out the console switches off by itself.

## How it works

The card has KNULLI's boot loader, Linux 4.9 kernel (with the drivers) and boot settings, byte for byte. Everything else
is ours: a 2.7 MB memory file system packed with the kernel, holding BusyBox, the C library, ALSA, Kirabako, and

| File (in `image/`) | |
|---|---|
| `init` | finds, repairs and mounts the card; installs updates; lays the installed one over the built-in system |
| `root/etc/kirabako/rc` | processor speed, clock, sound switches, `kbsys daemon`, then Kirabako, again if it ends; a message on the screen if it cannot start |
| `root/etc/kirabako/{power,setclock,sound,env,asound.conf}` | sleep/off/restart; the clock chips; the mixer; what Kirabako is told about the console; ALSA |
| `kbsys.c` | power button, right-hand card slot (mounted read-only; FAT32, exFAT, ext4), empty battery, brightness, the message screen |
| `kbimage.py` | partition table, boot image, start picture, update files, and a check of the finished card |
| `build-image.sh` | makes the image and the update file |
| `knulli-base.tar.xz` | the parts taken from KNULLI. Not in the repository: see "Build it" |

There is no Wi-Fi, Bluetooth, HDMI or stick lights: their drivers are not loaded or not driven.

## Build it

On Linux: `sudo apt install gcc-aarch64-linux-gnu make git python3 dosfstools mtools`, then

```sh
platform/rg-cubexx/image/build-image.sh OUTDIR [more-games.kbx ...]     # about a minute
```

The boot loader, kernel and a few libraries come unchanged from [KNULLI](https://github.com/knulli-cfw/knulli-linux) and are not in this
repository. Get them once: download KNULLI's release 20260511 for the RG CubeXX, unpack its squashfs, then

```sh
cd platform/rg-cubexx/image
python3 kbimage.py base knulli-h700-rg-cubexx-scarab-20260511.img.gz knulli-base.tar.xz UNPACKED-SQUASHFS
```

If you share an image, share it with `card-LICENSES.txt` (it is on the card, too): it says which parts are GPL and LGPL and where their
sources are.

It makes `kirabako-rg-cubexx.img.gz` and `kirabako-update-VERSION.kbu` (`KB_VERSION=` sets the name). An update can carry
everything except the kernel and `init`; a change to those needs the card to be flashed again.

## What has been tested

- `tests/test_cubexx_image.sh` (in ctest): the power button, the battery guard and the card slot, on the computer.
- `image/vm/test-image.py`: the finished image in QEMU, with Ubuntu's arm64 kernel, an SD card reader, a 720 × 720 screen, a
  sound card and a made-up pad with the CubeXX's codes: start, buttons, volume, brightness, clock, sleep, switching off, a
  dropped game, an update, damaged and wrong updates, updates that crash or hang, a power cut with repair, a second card.
- KNULLI's own kernel in QEMU: it starts the memory file system, mounts the card and runs Kirabako (no screen or sound
  there: the emulator has none of the CubeXX's chips).
- On a real RG CubeXX (since 24 December 2026, versions 2026.12.23 and 2026.12.24): it starts, quickly (first picture 2.3 s
  after the kernel), games run, and an update file was installed. Measured from its log: the screen shows 59.98 pictures a
  second; two of three games reached 59 to 60, a heavy one 54. Sleep, charging and the clock chip have not been reported
  on yet. **If something does not work, send `kirabako-log.txt`**; if the drive has no such file, say what the screen showed.

# Kirabako inside KNULLI

## How it works

Kirabako does not ship its own kernel. It sits on top of **KNULLI** (the community firmware for Anbernic's H700
handhelds), which already has working drivers for this device: the bootloader, the Linux kernel, screen, buttons
and sticks, sound (PipeWire), Wi-Fi and Bluetooth, the battery and charger, sleep, the power LED and the RGB lights.

KNULLI can apply an *overlay* file at every boot (`boot/overlay` on its FAT partition). Kirabako's overlay adds
two files to the system:

| File | What it does |
|---|---|
| `/usr/bin/kirabako` | Kirabako OS for Linux handhelds: draws straight to the framebuffer (`/dev/fb0`), reads the buttons through evdev, plays sound through ALSA. No SDL, no GPU. |
| `/etc/init.d/S31emulationstation` | Replaces the script that would start EmulationStation, so the console boots into Kirabako. Restarts Kirabako if it ever crashes, and falls back to EmulationStation after three quick failures so the console always stays usable. |

Nothing else in KNULLI is changed, so KNULLI keeps handling the system keys:

| Key | Does |
|---|---|
| Power, short press | Sleep (press again to wake) |
| Power, hold 2 s | Power off |
| Volume + / − | Volume |
| MENU + Volume + / − | Brightness |

## Install

You need an SD card of 8 GB or more. Everything on it is erased.

### Option A: ready-made image (simplest)

On your Mac (or Linux):

```sh
brew install mtools          # once (Linux: sudo apt install mtools)
platform/rg-cubexx/make-sd-image.sh
```

This downloads the official KNULLI image for the RG CubeXX (about 2 GB, checked against its SHA-256), adds
Kirabako, and writes `kirabako-rg-cubexx.img.gz`. It needs about 10 GB of free disk space and takes a few
minutes. Flash that file with **balenaEtcher** (or Raspberry Pi Imager → *Use custom*). Put the card in the
**left** slot (TF1) and switch the console on. The first boot takes longer (KNULLI expands its data partition).

### Option B: add Kirabako to a KNULLI card by hand

1. Flash KNULLI for the RG CubeXX (from knulli.org) with balenaEtcher.
2. Re-insert the card in your Mac. A drive called **KNULLI** appears.
3. Copy `platform/rg-cubexx/dist/overlay` into its `boot` folder, so the file is `KNULLI/boot/overlay`.
4. Eject, put the card in the console's left slot, power on.

If the card already has a `boot/overlay` file (from `knulli-save-overlay`), Option B replaces it.

## Using it

| CubeXX button | Kirabako |
|---|---|
| D-pad or left stick | D-pad |
| Y / B or X / A (left, middle, right) | A / B / C |
| L1 or L2 / R1 or R2 | L / R |
| START / SELECT | START / SELECT |
| hold START + SELECT (1 s) | back to the Kirabako menu from any program |

**Settings → Device** (only shown on a handheld) has brightness, sleep, restart, power off, the battery level,
Wi-Fi status, and **Open KNULLI**, which hands the console over to EmulationStation and its emulators until
the next restart.

To always start EmulationStation instead, create `/userdata/system/kirabako/use-knulli` (for example over
SSH or the KNULLI network share). To remove Kirabako, delete `boot/overlay` from the KNULLI drive.

### Cartridges

- **Installed software:** copy cartridge folders or `.kbx` files into the `kirabako` folder of the card's
  **SHARE** partition (`/userdata/kirabako` on the console; Kirabako creates it at the first start). They appear in the
  **Library** the next time you open it. The example games *Lantern Hop*, *Ring Run*, *Dewdrop Maze* and the 3D kart racer
  *Comet Circuit* are built in.
- **SD card cartridges:** a second card in the **right-hand slot** (FAT32 or exFAT) holding a cartridge (or several,
  at the top or in a `kirabako` folder) shows up on the **SD Card** screen. KNULLI mounts it under `/media/...`;
  Kirabako picks the first mounted folder there (`KIRABAKO_CARD_DIRS` changes this). Press SELECT on the SD Card
  screen before pulling the card out.
- **A game that starts by itself:** put `autostart.txt` in the SHARE drive's `kirabako` folder with the game's ID
  on its first line, and the console starts that game when it is switched on (hold START + SELECT for the menu;
  delete the file to stop it). Kirabako Studio's Export page → **Make for sharing → RG CubeXX card folder** makes a
  folder with the game, this file and, if wanted, Kirabako itself for a fresh KNULLI card.
- Native (compiled) cartridges are off; see [docs/CARTRIDGES.md](../../docs/CARTRIDGES.md).

⚠️ Untested on the device: where KNULLI mounts the right-hand card. If the SD Card screen never notices it, send me
`kirabako-log.txt` (it logs each card it finds) and the output of `mount` over SSH.

Kirabako's settings and library live in `/userdata/system/kirabako/`; its log is
`/userdata/system/logs/kirabako.log`. A copy, **`kirabako-log.txt`**, is put on the KNULLI drive about 20 seconds
after each start (and whenever Kirabako fails), so you can read it by putting the card in your Mac. It lists the
framebuffer mode, each input device with its button table, and the sound device.

### How fast is it?

Open developer mode (Settings → About, then hold **L + R**; or hold **START + SELECT** while switching on), then
choose **BENCHMARK**. It plays the six
heavy built-in titles and every installed Lua cartridge for 240 frames each without sound and shows the time each
frame took (update + draw; copying the picture to the screen comes on top). The results also go to the log, so they
appear in `kirabako-log.txt`. Over SSH, `kirabako --bench` prints the same table plus the cost of the screen copy.
60 FPS needs the whole frame under 16.7 ms; above that, games still run at full speed but draw less often.
The last line, **FOR KIRABAKO STUDIO**, is three numbers to type into the Studio (Play, Speed tab), so it can estimate
how fast your own games will run here.

### Different buttons?

Put a file `/userdata/system/kirabako/pad.cfg` on the card with lines like these and restart:

```
# evdev code = Kirabako button (A B C L R START SELECT UP DOWN LEFT RIGHT HOME NONE)
304=A
305=B
306=C
307=C
stick=2,3
```

`pad.cfg.example` (here, and on the console in `/usr/share/kirabako/`) lists the CubeXX's codes; the four lines above bring back A and B as they are printed on the console. The log file shows each input device and the table it got.

## Rebuilding the overlay

On Linux (or a Linux VM on the Mac) with an aarch64 cross compiler:

```sh
sudo apt install gcc-aarch64-linux-gnu e2fsprogs
platform/rg-cubexx/build-overlay.sh          # writes platform/rg-cubexx/dist/{kirabako,overlay,SHA256SUMS}
```

## Base image

| | |
|---|---|
| KNULLI release | Scarab 2026-05-11, `knulli-h700-rg-cubexx-scarab-20260511.img.gz` |
| SHA-256 | `a1f9a0bfff5639ab2415db7ca3d173a523a61fff368617d62111c599db517ef0` |
| Kernel | Allwinner BSP 4.9.170, 64-bit |
| C library | glibc 2.40 (the Kirabako built here needs ≥ 2.38) |

KNULLI is free software (see knulli.org and its source repositories). Kirabako adds files beside it and
modifies none of KNULLI's own files on the card.
