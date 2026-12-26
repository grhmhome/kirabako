# Kirabako on the Raspberry Pi 3B

(Kirabako's own handheld, on a Raspberry Pi Compute Module 0, uses this same bundle: see
[handheld/README.md](handheld/README.md).)

Kirabako installs on top of **Raspberry Pi OS Lite (64-bit)**, the current one based on Debian 13 "trixie". After a
restart the Pi boots straight into Kirabako on an HDMI screen, with a USB keyboard or gamepad. A USB card reader or
stick acts as the cartridge slot.

> **Status (Milestone 9, stage 1):** built and tested off the Pi only. The program and the install scripts are
> tested on Linux; the program also runs under ARM emulation. **None of it has run on a Raspberry Pi yet.** Your
> first boot is the first real test: see "If something is wrong" below.

## What you need

- A Raspberry Pi 3B, its power supply, a micro-SD card (8 GB or more), an HDMI screen
- A USB keyboard (needed once, to install) and/or a USB gamepad
- The Raspberry Pi Imager on your Mac: <https://www.raspberrypi.com/software/>
- The folder `kirabako-pi` from `platform/raspberry-pi/dist/` (or `kirabako-pi.tar.gz`, unpacked)

## Install (about 15 minutes)

1. **Write Raspberry Pi OS Lite to the card.** In Raspberry Pi Imager choose *Raspberry Pi 3*, then *Raspberry Pi
   OS (other) → Raspberry Pi OS Lite (64-bit)*, then your card. When it offers to customise the settings, set a
   user name and password. Turning on SSH and Wi-Fi is optional, but SSH makes the benchmark below easier.
2. **Copy Kirabako onto the card.** When Imager has finished, take the card out and put it back in the Mac. A drive
   called **bootfs** appears. Copy the whole `kirabako-pi` folder onto it, then eject the card.
3. **First start.** Put the card in the Pi, connect the screen and keyboard, and switch it on. The first start
   takes a minute or two and may restart once. Log in with the user name and password from step 1.
4. **Install:**

   ```sh
   sudo sh /boot/firmware/kirabako-pi/install.sh
   sudo reboot
   ```

   The Pi now starts in Kirabako.

## Using it

| Keyboard | Kirabako |
|---|---|
| Arrow keys | D-pad |
| Z, X, C | A, B, C |
| A, S | L, R |
| Enter | START |
| Right Shift or Backspace | SELECT |
| Esc (hold) | Home: back to the Kirabako menu |

USB gamepads work too, and are found when they are plugged in:

- pads with Linux's standard gamepad buttons (Xbox-style and most modern pads): the bottom button is A, the right
  one B;
- simple USB joysticks and SNES-style pads (which report "joystick" buttons): the buttons follow their labels
  (A, B; X and Y are C; L, R, SELECT, START).

**Testing a controller:** over SSH (or with the login prompt) run

```sh
/opt/kirabako/bin/kirabako --input-test
```

It lists every input device, what Kirabako takes it for and the codes it sends, then for 30 seconds shows each
button you press and the Kirabako button it becomes. If something is wrong, send me that output, or fix it
yourself with a `pad.cfg`: put lines like `289=A` (code = Kirabako button: A B C L R START SELECT UP DOWN LEFT RIGHT HOME NONE)
in `/var/lib/kirabako/pad.cfg` (`sudo nano /var/lib/kirabako/pad.cfg`) and restart Kirabako
(`sudo systemctl restart kirabako`). The format is the same as on the RG CubeXX (`platform/rg-cubexx/pad.cfg.example`).

**Cartridges:**

- **From your Mac:** put `.kbx` files or cartridge folders in **bootfs → kirabako → cartridges** (card in the Mac).
  They appear in the Library the next time Kirabako starts.
- **The cartridge slot:** a USB card reader with a card, or a USB stick, holding cartridges shows up on the
  **SD Card** screen. It is mounted read-only, so you can pull it out at any time. See "Making a cartridge card"
  below.
- The four example cartridges (Lantern Hop, Ring Run, Dewdrop Maze, Comet Circuit) are already in the Library.

### Making a cartridge card

Nothing is flashed: a cartridge card is an ordinary card with files on it.

1. **Format it on the Mac** (Disk Utility → the card → Erase): Format **MS-DOS (FAT)** for cards up to 32 GB, or
   **ExFAT** for bigger ones; Scheme **Master Boot Record**. That gives one partition, which is all Kirabako needs.
   (A card formatted ext4 on Linux works too.)
2. **Copy cartridges onto it:** `.kbx` files and/or cartridge folders (a folder with a `manifest.json` in it), either
   at the top of the card or in a folder called `kirabako`. Each one is a separate game on the card.
3. Put it in the USB card reader and plug the reader into the Pi. The **SD Card** screen shows the card's
   cartridges; ← → picks one and **A** asks before starting it.

The Mac adds hidden `._` files on FAT and exFAT cards; Kirabako ignores them. You can also put one cartridge's files
straight on the card (its `manifest.json` at the top): then the card *is* that cartridge.

**Switching off:** Settings → Device → Power off (it shuts the Pi down properly), then unplug.

## Options

Run the installer again with options to change them; your saves and settings stay.

```sh
sudo sh /boot/firmware/kirabako-pi/install.sh --audio headphones   # sound from the 3.5 mm jack (or hdmi; auto = HDMI first)
sudo sh /boot/firmware/kirabako-pi/install.sh --video native     # keep the screen's own resolution
sudo sh /boot/firmware/kirabako-pi/install.sh --keep-boot-text   # show the boot messages and the splash
```

```sh
sudo sh /boot/firmware/kirabako-pi/install.sh --boot fastest     # also switch off Bluetooth
sudo sh /boot/firmware/kirabako-pi/install.sh --boot normal      # put the boot back as Raspberry Pi OS had it
```

`--video 1280x720` (the default) puts the HDMI output in 720p. Kirabako's 240 × 240 picture then fills 720 × 720 at
exactly 3×, with the least drawing work for the Pi. With `native` on a 1080p screen it is 960 × 960 at 4×.

## Boot time

By default (`--boot fast`) the installer makes the Pi start faster:
- no pause before the kernel, the full CPU clock while booting, and no probing for a camera or ribbon-cable display;
- services a console does not need are switched off: waiting for the network, the daily package and manual-page
  jobs, the modem manager, the console keymap, and similar. Wi-Fi and SSH keep working; they just no longer hold
  up the start;
- **cloud-init** is switched off once the Pi's first start has finished. It applies the settings from Raspberry Pi
  Imager (your user, Wi-Fi, SSH) on that first start; what it set up stays, but on every later start it held
  everything back by about 4 seconds. Changing the Imager settings files on the boot partition afterwards has no
  effect until you run the installer with `--boot normal`;
- the boot partition (the small FAT one) is no longer disk-checked at every start, which everything waited for
  (about 1.3 s). The main partition is still checked;
- **swap** stays in compressed memory only (`Mechanism=zram` in `/etc/rpi/swap.conf.d/90-kirabako.conf`). Raspberry
  Pi OS's automatic setting also keeps a swap file, `/var/swap`, and resizes and attaches it at every start, which
  held everything back by about 2.4 s. rpi-swap's own start-up step (its "generator") also took 1.5 s or more,
  and systemd starts nothing until every such step has finished, so it is switched off (a link to `/dev/null` at
  `/etc/systemd/system-generators/rpi-swap-generator`) and Kirabako's own `kirabako-zram.service` sets up the
  same swap alongside the rest of the start, so nothing waits for it (compressed memory as large as the RAM, at
  most 2 GB). Check it with `swapon --show` (it should list `/dev/zram0`). If `/var/swap` is still there afterwards you
  can delete it (`sudo rm /var/swap`). A swap setting you made yourself is left alone;
- the kernel starts **without the initramfs** when it can mount the SD card by itself (an ext4 root partition on
  the SD card, with ext4, the SD card and its controller built into the kernel; the installer checks all of
  this). Raspberry Pi OS's initramfs is a 16 MB image that waits for every USB device before it mounts the main
  partition. **If the Pi ever stops starting** after this, put the card in your Mac, open `config.txt` on the
  bootfs drive and delete the line `auto_initramfs=0` near the end. When the installer keeps the initramfs it
  says why;
- Kirabako starts as early as possible: it no longer waits for the network or for every device to settle. It
  only waits (briefly) for the display driver's own screen, because the firmware's temporary one comes first, in
  the wrong size (720×480), and for the sound card to be ready.

`--boot fastest` also switches off **Bluetooth** (only needed for Bluetooth controllers). Everything switched off
is listed in `/etc/kirabako-boot-changes`, and `--boot normal` or `uninstall.sh` switches it back on.

Kirabako writes how long the whole start took to its log, for example
`first picture on screen 9.84 s after the kernel started` (this counts from the kernel, so the few seconds of
the Pi's firmware before it come on top). Over SSH: `journalctl -u kirabako -b | grep "first picture"`.

To see where the time goes (please send me the output), over SSH:

```sh
systemd-analyze
systemd-analyze critical-chain kirabako.service
systemd-analyze blame | head -15
```

## How fast is it? (please send me these)

- **On screen:** open developer mode, then choose **BENCHMARK**. It measures the heavy built-in games and every
  cartridge (about 20 seconds). Two ways into developer mode:
  - **Settings → About**, then hold **L + R** (keys **A + S**) for a second and a half;
  - or hold **START + SELECT** (Enter + Right Shift) while Kirabako starts.
- **Over SSH** (from your Mac: `ssh yourname@raspberrypi.local`):

  ```sh
  /opt/kirabako/bin/kirabako --bench --games-dir /opt/kirabako/cartridges
  ```

  This prints the same table plus the cost of copying a frame to the screen. 60 FPS needs everything under
  16.7 ms per frame.

## If something is wrong

- **The log:** put the card in your Mac and open **bootfs → kirabako → kirabako-log.txt**. It is copied there
  20 seconds after Kirabako starts and whenever it stops. It lists the screen mode, every input device and the
  sound device Kirabako found. Over SSH: `journalctl -u kirabako -b`.
- **If Kirabako crashes three times in a minute,** the Pi falls back to the normal login prompt.
- **For the login prompt on purpose:** Settings → Device → Linux console. `sudo systemctl start kirabako` brings it
  back without restarting.
- **No sound:** sound goes to the HDMI screen by default; for the 3.5 mm jack use `--audio headphones` (see Options).
- **Black screen or wrong size:** try `--video native`. If that does not help, send me the log.
- **"FAT-fs (mmcblk0p1): Volume was not properly unmounted"** in `dmesg`: the boot partition was in use when the
  power went off at some point (pulling the plug instead of Power off). The message alone does no harm, but
  Linux keeps showing it until the partition is checked, and fast boot no longer checks it at every start. To
  check it once (a few seconds; if it says the target is busy, go back to Kirabako's home screen and try again):

  ```sh
  sudo umount /boot/firmware && sudo fsck.vfat -a /dev/mmcblk0p1; sudo mount /boot/firmware
  ```

  Using **Power off** or **Restart** in Kirabako's Settings → Device avoids it.

## Removing it

```sh
sudo sh /opt/kirabako/uninstall.sh            # keeps saves and settings in /var/lib/kirabako
sudo sh /opt/kirabako/uninstall.sh --purge    # removes those too
sudo reboot
```

The boot settings are put back exactly as they were before the first install.

## What the installer changes

| Where | What |
|---|---|
| `/opt/kirabako/` | the program, the example cartridges, start/stop helpers |
| `/var/lib/kirabako/` | saves, settings, library, `cartridges/` (owned by the `kirabako` system user, which cannot log in; if your Pi's own login is already called `kirabako`, that account is used instead and `uninstall.sh --purge` leaves it alone) |
| `/etc/systemd/system/kirabako.service` | starts Kirabako on the first text console at boot (instead of the login prompt there) |
| `/etc/udev/rules.d/99-kirabako-card.rules`, `kirabako-card@.service` | mount USB card readers and sticks read-only under `/media/kirabako/` |
| `/etc/sudoers.d/kirabako` | lets Kirabako run `systemctl poweroff` and `systemctl reboot`, nothing else |
| `/etc/kirabako.conf` | your options |
| `/boot/firmware/cmdline.txt` | quiet boot (`console=tty3 quiet loglevel=3 logo.nologo vt.global_cursor_default=0 consoleblank=0`) and the HDMI mode (`video=HDMI-A-1:1280x720@60`); the original is kept as `cmdline.txt.kirabako-backup` |
| `/boot/firmware/config.txt` | in a marked block: `disable_splash=1`, and for a fast boot `boot_delay=0 initial_turbo=30 camera_auto_detect=0 display_auto_detect=0`, plus `auto_initramfs=0` when the kernel can do without its initramfs; the original is kept as `config.txt.kirabako-backup` |
| services (fast boot) | switched off if they were on, listed in `/etc/kirabako-boot-changes`: `NetworkManager-wait-online`, `systemd-networkd-wait-online`, `apt-daily` and `apt-daily-upgrade` timers, `man-db.timer`, `e2scrub_reap`, `keyboard-setup`, `ModemManager`, `triggerhappy`; cloud-init (`/etc/cloud/cloud-init.disabled`, after the first start); with `--boot fastest` also `hciuart` and `bluetooth` |
| `/etc/rpi/swap.conf.d/90-kirabako.conf` (fast boot) | `Mechanism=zram` (swap in compressed memory, no swap file); removed by `--boot normal` or `uninstall.sh` |
| `/etc/systemd/system-generators/rpi-swap-generator` → `/dev/null` (fast boot) | rpi-swap's slow generator switched off; `kirabako-zram.service` (in `/etc/systemd/system`, script in `/opt/kirabako/lib`) sets up the swap instead; `--boot normal` or `uninstall.sh` undo both |
| `/etc/fstab` (fast boot) | the boot partition's check number (last field of the `/boot/firmware` line) set to 0; the old value is in `/etc/kirabako-boot-changes` and put back by `--boot normal` or `uninstall.sh` |
| `/boot/firmware/kirabako/` | the `cartridges` folder you can fill from your Mac, and the log |

## Building the bundle yourself

On Linux with an ARM64 cross compiler (`sudo apt install gcc-aarch64-linux-gnu`):

```sh
platform/raspberry-pi/build.sh          # → platform/raspberry-pi/dist/kirabako-pi/ and kirabako-pi.tar.gz
```

On the Pi itself: `sudo apt install gcc`, then `CC=gcc platform/raspberry-pi/build.sh`.
