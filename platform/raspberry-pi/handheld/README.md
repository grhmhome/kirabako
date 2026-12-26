# The Kirabako handheld

Kirabako's own console, and its **minimum hardware** from now on: a slim handheld around a Raspberry Pi Compute
Module 0, with a 720 × 720 screen and a full-size SD slot for cartridges. The shell is printed at home; the circuit
board comes from a board maker with **everything soldered on**, so putting it together takes a screwdriver only.

> **Status:** the software side is done and checked against the real Raspberry Pi kernel in an emulator (see *What
> was tested*). **No board has been drawn or built yet.** The pin list below is what the board must follow.

## Minimum hardware

| Part | Minimum | On this board |
|---|---|---|
| Processor | 4 × Cortex-A53, 1.0 GHz | Raspberry Pi Compute Module 0 **Lite, without Wi-Fi** (CM0000000), 39 × 33 × 2.8 mm |
| Memory | 512 MB | on the module |
| Screen | 720 × 720, 60 Hz | TDO TL040HDS31, 4.0", picture 71.93 mm square, two-lane MIPI (or one that behaves the same) |
| Cartridges | a full-size SD slot | spring-eject (push-push) SD socket, Hirose DM1AA-SF-PEJ(82), 2.9 mm high, on the second card controller |
| System | a microSD card, 8 GB | microSD socket inside the shell |
| Controls | D-pad, A B C, L R, START, SELECT, HOME, power | flat switches under printed buttons |

It must be the module **without** Wi-Fi: with Wi-Fi, the radio uses the card controller the cartridge slot needs.
Every chip below has a driver in the standard Raspberry Pi system, which is why it was chosen.

| Job | Chip | Notes for the drawing |
|---|---|---|
| Sound | WM8960 | I2C address 0x1A, its own 24 MHz oscillator, headphone switch on JD2 (LINPUT3), speaker on SPK_LP/LN |
| Battery gauge | MAX17048 | I2C address 0x36 |
| Clock | PCF8563 | I2C address 0x51, 32.768 kHz crystal, kept running from the battery |
| Charging | BQ24074 or similar | USB-C, 5 V only (two 5.1 kΩ resistors on CC); charge current about 0.5 A; placed away from the battery; the battery's temperature sensor on its TS pin, with the resistors chosen so that charging pauses at 45 °C; charging light by the light hole |
| 5 V for the module | a boost converter, 2 A or more | the module takes 5 V; add 3.3 V for the chips, the screen and both card slots |
| Power button | a push-button switch chip with a "pressed" output and a "switch off" input | both low when active |
| Screen light | a constant-current LED driver with a PWM input | to the panel's data sheet |
| Battery | 3.7 V lithium polymer **with protection circuit, a built-in 10 kΩ temperature sensor (three wires)** and plug, 8 × 50 × 60 mm, about 3,000 mAh, certified to IEC 62133-2 and UN 38.3 | **reverse-polarity protection (a P-channel MOSFET) at the plug, and + and - printed next to it** |

## The shell

The 3D design is an upright handheld, 100 × 178 mm: 6.8 mm thick behind the screen, 21.1 mm at the grip. The board only
fills the lower half. What it needs from the board:

- the cartridge socket at the top edge on the back, its mouth upwards, between L and R (side-push switches at the corners);
- SELECT, HOME, START in one row under the screen. The screen's ribbon passes under HOME, so HOME is **two switches side
  by side, wired together** (one GPIO);
- the D-pad on four switches, A B C in a rising row, the speaker and charging light to their right;
- on the bottom edge, seen from the front: power, USB-C, headphones;
- the Compute Module below the battery, in front of the air slots in the back.

## Pins

The module brings out GPIO 0 to 27. All 28 are used.

| GPIO | Use | | GPIO | Use |
|---|---|---|---|---|
| 0 | L | | 14 | screen reset (low = reset) |
| 1 | R | | 15 | power button pressed (low) |
| 2, 3 | I2C data, clock | | 16 | START |
| 4 | switch off (low = off) | | 17 | HOME |
| 5, 6, 7, 8 | up, down, left, right | | 18, 19 | sound: bit clock, word clock |
| 9, 10, 11 | A, B, C | | 20, 21 | sound: from the chip, to the chip |
| 12 | screen light (PWM, 20 kHz) | | 22, 23 | cartridge slot: clock, command |
| 13 | SELECT | | 24, 25, 26, 27 | cartridge slot: data 0 to 3 |

- Every button connects its pin to ground; no resistors are needed (the module pulls the pins up).
- GPIO 4 must stay high while the module starts: its own pull-up does that.
- The microSD card with the system goes to the module's SD pins (Lite), the screen to its DSI1 (lanes 0, 1 and clock).
- The cartridge slot has no "card in" switch to connect: the system looks once a second. 22 to 27 need short, equally
  long tracks with 3.3 V on the socket.
- HOME held goes to the home screen. HOME + up/down is the volume, HOME + left/right the brightness.

`kirabako-handheld.dts` is the same list for the Linux kernel. If a pin changes on the board, change it there.

## The battery

This is the part that can cause a fire, so these four things belong in every version. They are meant to lower the risk;
someone qualified should check the board before it is first switched on.

- **Plugs are not standard.** Some makers swap + and -. Check the battery's plug against the board's marks with a
  multimeter before plugging it in for the first time.
- **No charging when hot.** The battery's own sensor must reach the charger chip. Do not let the board maker replace it
  with a fixed resistor.
- **Print the shell in ASA or ABS** (PETG is second best), not PLA: PLA softens at about 55 to 60 °C, which the board
  may reach while playing and charging, and a parked car in the sun can.
- **Never use a swollen or dented battery**, and leave its wires clear of the screw posts and the seam.

The installer also makes the processor slow down from 70 °C (`temp_limit=70`), below Raspberry Pi's own 85 °C.

## Ordering without soldering

1. **Draw the board** (KiCad) in the outline from the 3D design, from the pin list above and the chips' data sheets.
   This is the next step, and the one that needs someone to check it before money is spent.
2. **Order it assembled.** At PCBWay: *PCB Assembly*, *turnkey* (they buy the parts), both sides. Ask them to buy the
   Compute Module 0 or say you will send it, and to solder it by its edge pads. Ask for a **test**: 5 V and 3.3 V
   present, and the module starts from a card you supply.
3. **Print** the shell and the buttons.
4. **Put it together:** buttons, screen and its ribbon, back plate, board, speaker plug, battery plug, back, four screws.

Order one or two first. A first board rarely works in every detail.

## Installing Kirabako

The handheld has no keyboard and no network, so the card is prepared in a Raspberry Pi 3B:

1. Write **Raspberry Pi OS Lite (64-bit)** to a microSD card and copy the folder `kirabako-pi` onto its *bootfs* drive
   (see the main [README](../README.md), steps 1 to 3).
2. Start the Pi 3B with it, log in and type:

   ```sh
   sudo sh /boot/firmware/kirabako-pi/install.sh --board handheld
   sudo poweroff
   ```
3. Move the card into the handheld. It starts in Kirabako.

On a Compute Module 0 itself the installer recognises the board, and `--board` is not needed.

Set the date and time once in **Settings → Device**; the clock chip keeps it. If the sound chip has a second speaker,
put `SPEAKERS=2` in `/etc/kirabako.conf` (with one speaker, both channels are mixed to it, also in the headphones).

## What was tested

- The overlay fits onto the Compute Module 0's own device tree, and the Pi 3B's.
- Raspberry Pi's own kernel (6.18.33) starts with both in an emulator (QEMU). There it found all 12 buttons and the power
  button on their pins with their codes, the screen light, both card controllers with the slot on 22 to 27, the
  sound pins, the switch-off pin, and the three I2C chips at their addresses (the emulator has no such chips, so only
  that their drivers were called).
- The installer, the start script, the cartridge-slot mounting and the HOME combinations have automatic tests.
- **Not tested, because nothing exists to test it on:** the screen's picture, sound, charging, the battery reading,
  a real card in the slot, switching off, and the speed on a real module.
