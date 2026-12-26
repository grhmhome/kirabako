#!/bin/sh
# Installs Kirabako on Raspberry Pi OS Lite (64-bit, Debian 13 "trixie" or newer) on a Raspberry Pi 3B, or on the
# Kirabako handheld's own board (a Compute Module 0; see handheld/README.md).
# After a restart the Pi boots straight into Kirabako.
#
#   sudo sh install.sh [--audio auto|hdmi|headphones] [--video 1280x720|1920x1080|native] [--keep-boot-text]
#                      [--boot fast|fastest|normal] [--board auto|pi|handheld]
#
#   --board   auto (default): handheld on a Compute Module 0, otherwise pi. handheld turns on that board's screen,
#             buttons, sound, battery gauge, clock and cartridge slot (the overlay kirabako-handheld)
#   --audio   where sound goes (default auto: the HDMI screen if it has sound, else the headphone jack)
#   --video   HDMI mode; 1280x720 (default) shows the console at 3x (720x720) and is the cheapest to draw;
#             native keeps whatever the screen and the Pi agree on
#   --keep-boot-text  leave the kernel's boot messages and rainbow splash alone
#   --boot    fast (default): no boot delay, turbo clock while booting, no camera/DSI-display probing, no disk
#             check of the boot partition, cloud-init off once the Pi's first-start setup is done, swap in
#             compressed memory only (no swap file; set up by kirabako-zram.service instead of rpi-swap's
#             slow generator), the kernel started without the initramfs when it can mount the SD card by
#             itself, and services a console does not need switched off (waiting for the network, daily apt and
#             man-db jobs, modem manager, console keymap, ...); fastest: also Bluetooth; normal: none of this.
#             Everything switched off is recorded and switched back on by uninstall.sh or --boot normal
# Run it again to change these; sudo sh uninstall.sh removes Kirabako.
# KB_ROOT (tests only) installs into a fake root folder instead of /.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
R="${KB_ROOT:-}"
AUDIO=auto
VIDEO=1280x720
QUIET=yes
BOOT=fast
BOARD=auto
while [ $# -gt 0 ]; do
    case "$1" in
        --audio) AUDIO="${2:-}"; shift 2 ;;
        --video) VIDEO="${2:-}"; shift 2 ;;
        --keep-boot-text) QUIET=no; shift ;;
        --boot) BOOT="${2:-}"; shift 2 ;;
        --board) BOARD="${2:-}"; shift 2 ;;
        -h|--help) sed -n '2,22p' "$0"; exit 0 ;;
        *) echo "install.sh: unknown option $1 (try --help)"; exit 2 ;;
    esac
done
case "$AUDIO" in auto|hdmi|headphones) ;; *) echo "install.sh: --audio is auto, hdmi or headphones"; exit 2 ;; esac
case "$BOOT" in fast|fastest|normal) ;; *) echo "install.sh: --boot is fast, fastest or normal"; exit 2 ;; esac
case "$VIDEO" in native|[0-9]*x[0-9]*) ;; *) echo "install.sh: --video is WIDTHxHEIGHT (e.g. 1280x720) or native"; exit 2 ;; esac
case "$BOARD" in auto|pi|handheld) ;; *) echo "install.sh: --board is auto, pi or handheld"; exit 2 ;; esac
say() { echo "kirabako: $*"; }
if [ "$BOARD" = auto ]; then
    BOARD=pi
    if [ -r "$R/proc/device-tree/model" ]; then
        case "$(tr -d '\000' < "$R/proc/device-tree/model")" in *"Compute Module 0"*) BOARD=handheld ;; esac
    fi
fi
[ "$BOARD" = handheld ] && VIDEO=native

if [ -z "$R" ]; then
    [ "$(id -u)" = 0 ] || { echo "Run it with sudo: sudo sh $0"; exit 1; }
    [ "$(uname -m)" = aarch64 ] || { echo "Kirabako needs the 64-bit Raspberry Pi OS (this system is $(uname -m))."; exit 1; }
    GLIBC="$(getconf GNU_LIBC_VERSION 2>/dev/null | sed 's/[^0-9.]//g')"
    case "$GLIBC" in
        2.3[89]*|2.[4-9][0-9]*|[3-9].*) ;;
        *) echo "This system's C library is ${GLIBC:-unknown}; Kirabako needs 2.38 or newer (Raspberry Pi OS based on Debian 13 'trixie')."; exit 1 ;;
    esac
fi
[ -x "$HERE/bin/kirabako" ] || [ -f "$HERE/bin/kirabako" ] || { echo "install.sh: $HERE/bin/kirabako is missing"; exit 1; }

# --- files
say "installing to $R/opt/kirabako"
mkdir -p "$R/opt/kirabako/bin" "$R/opt/kirabako/lib" "$R/opt/kirabako/cartridges"
# copied next to the old one, then renamed over it: the old program may still be running (Linux refuses to
# overwrite a running program, but a rename is fine; it keeps running from the old copy until it restarts)
put() {   # put SOURCE DEST MODE
    cp "$1" "$2.kirabako-new" && chmod "$3" "$2.kirabako-new" && mv -f "$2.kirabako-new" "$2"
}
put "$HERE/bin/kirabako" "$R/opt/kirabako/bin/kirabako" 0755
rm -f "$R"/opt/kirabako/cartridges/*.kbx
cp "$HERE"/cartridges/*.kbx "$R/opt/kirabako/cartridges/" 2>/dev/null || true
for f in kirabako-start kirabako-after kirabako-copylog kirabako-card kirabako-zram kirabako-clock; do
    put "$HERE/files/$f" "$R/opt/kirabako/lib/$f" 0755
done
cp "$HERE/README.md" "$R/opt/kirabako/README.md" 2>/dev/null || true
cp "$HERE/uninstall.sh" "$R/opt/kirabako/uninstall.sh"
[ -f "$HERE/VERSION" ] && cp "$HERE/VERSION" "$R/opt/kirabako/VERSION"
cat > "$R/etc/kirabako.conf" <<CONF
# Kirabako on this Raspberry Pi (written by install.sh; run it again to change)
BOARD=$BOARD
AUDIO=$AUDIO
VIDEO=$VIDEO
# extra options for the kirabako program, e.g. KIRABAKO_ARGS="--scale-mode fill"
KIRABAKO_ARGS=""
CONF

# --- the kirabako user (no login), its data folder, and the games folder on the boot partition. If an account
# called kirabako already exists (e.g. the Pi's own login was given that name) it is used and never removed:
# uninstall.sh --purge only deletes the user when this file says the installer made it
if ! getent passwd kirabako > /dev/null 2>&1; then
    say "creating the kirabako user"
    useradd --system --user-group --home-dir /var/lib/kirabako --no-create-home --shell /usr/sbin/nologin kirabako
    echo "made by install.sh; uninstall.sh --purge removes it" > "$R/etc/kirabako-user-created"
elif [ ! -e "$R/etc/kirabako-user-created" ]; then
    say "using the existing kirabako account (it stays if Kirabako is removed)"
fi
for g in video input audio render tty; do
    if getent group "$g" > /dev/null 2>&1; then usermod -a -G "$g" kirabako; fi
done
mkdir -p "$R/var/lib/kirabako/cartridges" "$R/media/kirabako"
chown -R kirabako:kirabako "$R/var/lib/kirabako" 2>/dev/null || true
if [ -d "$R/boot/firmware" ]; then
    mkdir -p "$R/boot/firmware/kirabako/cartridges"
    cat > "$R/boot/firmware/kirabako/README.txt" <<'TXT'
Kirabako on this Raspberry Pi

cartridges/        put .kbx files or cartridge folders here (from your computer: this is the SD card's
                   "bootfs" drive); they appear in Kirabako's Library after the next start
kirabako-log.txt   what Kirabako found when it started (screen, controllers, sound) - send it if something is wrong
TXT
fi

# --- systemd units, the card rule, the power-off permission
mkdir -p "$R/etc/systemd/system" "$R/etc/udev/rules.d" "$R/etc/sudoers.d"
cp "$HERE/files/kirabako.service" "$R/etc/systemd/system/kirabako.service"
cp "$HERE/files/kirabako-card@.service" "$R/etc/systemd/system/kirabako-card@.service"
cp "$HERE/files/kirabako-zram.service" "$R/etc/systemd/system/kirabako-zram.service"
cp "$HERE/files/99-kirabako-card.rules" "$R/etc/udev/rules.d/99-kirabako-card.rules"
chmod 0644 "$R/etc/systemd/system/kirabako.service" "$R/etc/systemd/system/kirabako-card@.service" \
           "$R/etc/systemd/system/kirabako-zram.service" "$R/etc/udev/rules.d/99-kirabako-card.rules"
cp "$HERE/files/kirabako.sudoers" "$R/etc/sudoers.d/kirabako.tmp"
chmod 0440 "$R/etc/sudoers.d/kirabako.tmp"
if visudo -cf "$R/etc/sudoers.d/kirabako.tmp" > /dev/null; then
    mv -f "$R/etc/sudoers.d/kirabako.tmp" "$R/etc/sudoers.d/kirabako"
else
    rm -f "$R/etc/sudoers.d/kirabako.tmp"
    say "warning: the sudo rule did not validate; Power off from Kirabako's menu will not work"
fi

# --- boot: quiet text, HDMI mode (backups first, once)
CMD="$R/boot/firmware/cmdline.txt"
CFG="$R/boot/firmware/config.txt"
if [ -f "$CMD" ]; then
    [ -f "$CMD.kirabako-backup" ] || cp "$CMD" "$CMD.kirabako-backup"
    line="$(head -n 1 "$CMD.kirabako-backup")"
    out=""
    for tok in $line; do
        case "$tok" in video=HDMI-A-1:*) continue ;; esac
        # the handheld's screen reset and power button use the serial port's pins
        [ "$BOARD" = handheld ] && case "$tok" in console=serial0,*|console=ttyS0,*|console=ttyAMA0,*) continue ;; esac
        if [ "$QUIET" = yes ] && [ "$tok" = console=tty1 ]; then tok=console=tty3; fi
        out="$out $tok"
    done
    if [ "$QUIET" = yes ]; then
        for add in quiet loglevel=3 logo.nologo vt.global_cursor_default=0 consoleblank=0; do
            case " $out " in *" $add "*) ;; *) out="$out $add" ;; esac
        done
    fi
    [ "$VIDEO" != native ] && out="$out video=HDMI-A-1:${VIDEO}@60"
    echo "${out# }" > "$CMD"
    say "boot options: ${out# }"
fi
# Can the kernel start without Raspberry Pi OS's initramfs? That 16 MB image is loaded and unpacked at every
# start and waits for every USB device before it mounts the root partition. The kernel can mount it by itself
# when the root is an ext4 partition on the SD card and ext4, the SD card and its controller are built into the
# kernel (not loadable modules); anything else (encryption, a USB disk, an explicit initramfs line) keeps it.
initramfs_skippable() {
    why="no config.txt or cmdline.txt"
    [ -f "$CFG" ] && [ -f "$CMD" ] || return 1
    why="config.txt names an initramfs file"
    grep -qE '^[[:space:]]*initramfs[[:space:]]' "$CFG" && return 1
    why="config.txt has no auto_initramfs=1"
    grep -qE '^[[:space:]]*auto_initramfs=1' "$CFG" || return 1
    root=""; fst=ext4
    for tok in $(head -n 1 "$CMD"); do
        case "$tok" in
            root=*) root="${tok#root=}" ;;
            rootfstype=*) fst="${tok#rootfstype=}" ;;
            cryptdevice=*|rd.*|boot=*|resume=*|init=*) why="the boot line has $tok"; return 1 ;;
        esac
    done
    why="root=$root is not an SD-card partition"
    case "$root" in PARTUUID=*|/dev/mmcblk*) ;; *) return 1 ;; esac
    why="the root file system is $fst"
    [ "$fst" = ext4 ] || return 1
    why="no SD card (mmcblk0)"
    [ -e "$R/sys/block/mmcblk0" ] || return 1
    bi="$R/lib/modules/$(uname -r)/modules.builtin"
    why="ext4 is not built into the kernel ($bi)"
    grep -q 'kernel/fs/ext4/ext4.ko' "$bi" 2> /dev/null || return 1
    why="the SD card driver mmc_block is not built into the kernel"
    grep -q '/mmc_block.ko' "$bi" || return 1
    why="the SD card controller was not found"
    d="$(readlink -f "$R/sys/block/mmcblk0/device" 2> /dev/null)" || return 1
    [ -n "$d" ] || return 1
    d="$(dirname "$d")"     # the card's own driver is mmc_block; walk up to the controller
    while [ "$d" != / ] && [ "$d" != "$R/sys" ] && [ ! -e "$d/driver" ]; do d="$(dirname "$d")"; done
    [ -e "$d/driver" ] || return 1
    drv="$(readlink -f "$d/driver")"
    if [ -e "$drv/module" ] && [ -e "$(readlink -f "$drv/module")/initstate" ]; then
        why="the SD card controller ($(basename "$drv")) is a loadable module"
        return 1
    fi
    return 0
}
if [ -f "$CFG" ]; then
    [ -f "$CFG.kirabako-backup" ] || cp "$CFG" "$CFG.kirabako-backup"
    sed '/^# --- kirabako ---$/,/^# --- end kirabako ---$/d' "$CFG" > "$CFG.tmp"
    lines=""
    [ "$QUIET" = yes ] && lines="disable_splash=1"
    # boot_delay: no pause before the kernel; initial_turbo: full clock for the first 30 s (within the firmware's
    # limits); no probing for a camera or a ribbon-cable display
    [ "$BOOT" != normal ] && lines="$lines boot_delay=0 initial_turbo=30 camera_auto_detect=0 display_auto_detect=0"
    if [ "$BOOT" != normal ] && initramfs_skippable; then
        lines="$lines auto_initramfs=0"
        say "the kernel now starts without the initramfs. If the Pi ever stops starting: put the card in your"
        say "computer and delete the line auto_initramfs=0 near the end of config.txt on the bootfs drive"
    elif [ "$BOOT" != normal ]; then
        say "the kernel keeps its initramfs: $why"
    fi
    if [ "$BOARD" = handheld ]; then
        # the board has no HAT to ask (pins 0 and 1 are L and R), no serial port, and its own sound chip
        lines="$lines enable_uart=0 force_eeprom_read=0 dtparam=audio=off"
        # a closed plastic case with a battery in it: slow the processor down earlier than the usual 85 degrees
        lines="$lines temp_limit=70"
        sed '/^[[:space:]]*#/d' "$CFG.tmp" | grep -q 'dtoverlay=vc4-kms-v3d' || lines="$lines dtoverlay=vc4-kms-v3d"
        lines="$lines dtoverlay=kirabako-handheld"
    fi
    if [ -n "$lines" ]; then
        { echo "# --- kirabako ---"; echo "[all]"; for l in $lines; do echo "$l"; done; echo "# --- end kirabako ---"; } >> "$CFG.tmp"
    fi
    mv -f "$CFG.tmp" "$CFG"
fi

if [ "$BOARD" = handheld ]; then
    mkdir -p "$R/boot/firmware/overlays"
    cp "$HERE/handheld/kirabako-handheld.dtbo" "$R/boot/firmware/overlays/kirabako-handheld.dtbo"
    say "the Kirabako handheld's board: screen, buttons, sound, battery, clock and cartridge slot"
else
    rm -f "$R/boot/firmware/overlays/kirabako-handheld.dtbo"
fi

# --- boot time: switch off what a console does not need (recorded, so it can be switched back on)
REC="$R/etc/kirabako-boot-changes"
# sets the boot-check number (6th field) of /boot/firmware's line in /etc/fstab and prints the old one; the file
# is only replaced if it still has the same number of lines
fstab_boot_pass() {
    F="$R/etc/fstab"
    [ -f "$F" ] || return 1
    old="$(awk '$1 !~ /^#/ && $2 == "/boot/firmware" && NF == 6 && $6 ~ /^[0-9]+$/ { print $6; exit }' "$F")"
    [ -n "$old" ] || return 1
    awk -v p="$1" '$1 !~ /^#/ && $2 == "/boot/firmware" && NF == 6 && $6 ~ /^[0-9]+$/ && match($0, /[0-9]+[ \t]*$/) {
        t = substr($0, RSTART); d = t; sub(/[ \t]*$/, "", d); $0 = substr($0, 1, RSTART - 1) p substr(t, length(d) + 1) } { print }' \
        "$F" > "$F.kirabako-tmp" || return 1
    if [ -s "$F.kirabako-tmp" ] && [ "$(wc -l < "$F")" = "$(wc -l < "$F.kirabako-tmp")" ]; then cat "$F.kirabako-tmp" > "$F"; fi
    rm -f "$F.kirabako-tmp"
    echo "$old"
}
restore_boot() {
    [ -f "$REC" ] || return 0
    while read -r what; do
        case "$what" in
            cloud-init) rm -f "$R/etc/cloud/cloud-init.disabled" ;;
            fsck-boot=*) fstab_boot_pass "${what#fsck-boot=}" > /dev/null || true ;;
            swap-zram) rm -f "$R/etc/rpi/swap.conf.d/90-kirabako.conf" ;;
            swap-gen) rm -f "$R/etc/systemd/system-generators/rpi-swap-generator" "$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf"
                      systemctl disable kirabako-zram.service > /dev/null 2>&1 || true ;;
            ?*) systemctl enable "$what" > /dev/null 2>&1 || true ;;
        esac
    done < "$REC"
    rm -f "$REC"
}
if [ "$BOOT" = normal ]; then
    restore_boot
else
    UNITS="NetworkManager-wait-online.service systemd-networkd-wait-online.service apt-daily.timer apt-daily-upgrade.timer
           man-db.timer e2scrub_reap.service keyboard-setup.service ModemManager.service triggerhappy.service triggerhappy.socket"
    [ "$BOOT" = fastest ] && UNITS="$UNITS hciuart.service bluetooth.service"
    touch "$REC"
    off=""
    for u in $UNITS; do
        if systemctl is-enabled --quiet "$u" 2> /dev/null; then
            systemctl disable "$u" > /dev/null 2>&1 || true
            grep -qx "$u" "$REC" || echo "$u" >> "$REC"
            off="$off $u"
        fi
    done
    # cloud-init applies Raspberry Pi Imager's settings (user, Wi-Fi, SSH) on the first start and then only holds
    # every later start back by seconds; what it set up (accounts, network files) stays. Left on until that first
    # start has finished
    if [ -d "$R/etc/cloud" ] && [ ! -e "$R/etc/cloud/cloud-init.disabled" ]; then
        if [ -e "$R/var/lib/cloud/instance/boot-finished" ]; then
            touch "$R/etc/cloud/cloud-init.disabled"
            grep -qx cloud-init "$REC" || echo cloud-init >> "$REC"
            off="$off cloud-init"
        else
            say "cloud-init left on: the Pi's first-start setup has not finished (restart, then run this again)"
        fi
    fi
    # swap: compressed memory (zram) only. Raspberry Pi OS's automatic choice also keeps /var/swap as zram's
    # writeback file and resizes and attaches it at every start (about 2.4 s on a Pi 3B), and rpi-swap's
    # generator itself takes 1.5 s or more, while systemd starts nothing until every generator has finished. So
    # rpi-swap's generator is switched off (a link to /dev/null in /etc/systemd/system-generators) and
    # kirabako-zram.service sets up the same swap alongside the rest of the start: compressed memory as large as
    # the RAM, at most 2 GB. A swap Mechanism you set yourself is left alone
    SW="$R/etc/rpi/swap.conf.d/90-kirabako.conf"
    user_swap=no
    for f in "$R/etc/rpi/swap.conf" "$R"/etc/rpi/swap.conf.d/*.conf; do
        if [ -f "$f" ] && [ "$f" != "$SW" ] && grep -qs '^[[:space:]]*Mechanism[[:space:]]*=' "$f"; then user_swap=yes; fi
    done
    if [ "$user_swap" = yes ]; then
        say "swap left as you set it"
    elif [ -f "$R/etc/rpi/swap.conf" ]; then
        if [ ! -e "$SW" ]; then
            mkdir -p "$R/etc/rpi/swap.conf.d"
            printf '%s\n' "# written by Kirabako's install.sh (--boot fast): swap in compressed memory only, without the" \
                "# swap file /var/swap; --boot normal and uninstall.sh remove this file" "[Main]" "Mechanism=zram" > "$SW"
            grep -qx swap-zram "$REC" || echo swap-zram >> "$REC"
            off="$off swap-file"
        fi
        MASK="$R/etc/systemd/system-generators/rpi-swap-generator"
        if [ -e "$R/usr/lib/systemd/system-generators/rpi-swap-generator" ] && \
           { [ ! -e "$MASK" ] || [ "$(readlink "$MASK" 2> /dev/null)" = /dev/null ]; }; then
            mkdir -p "$R/etc/systemd/system-generators"
            [ -L "$MASK" ] || ln -s /dev/null "$MASK"
            # the previous version had systemd's zram generator make the swap; on the Pi that made none
            rm -f "$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf"
            systemctl enable kirabako-zram.service > /dev/null 2>&1 || true
            grep -qx swap-gen "$REC" || echo swap-gen >> "$REC"
            off="$off rpi-swap-generator"
        fi
    fi
    # the FAT boot partition is checked at every start (about a second on a Pi 3B) and everything waits for it
    if ! grep -q '^fsck-boot=' "$REC"; then
        old="$(fstab_boot_pass 0 2> /dev/null || true)"
        if [ -n "$old" ] && [ "$old" != 0 ]; then
            echo "fsck-boot=$old" >> "$REC"
            off="$off boot-partition-check"
        fi
    fi
    [ -n "$off" ] && say "switched off for a faster boot:$off"
    [ -s "$REC" ] || rm -f "$REC"
fi

# --- start at boot instead of the login prompt on tty1
systemctl daemon-reload
systemctl disable getty@tty1.service > /dev/null 2>&1 || true
systemctl enable kirabako.service
udevadm control --reload > /dev/null 2>&1 || true
say "done. Restart the Pi (sudo reboot) and it starts in Kirabako."
say "For the login prompt: Settings > Device > Linux console in Kirabako (or log in over SSH)."
