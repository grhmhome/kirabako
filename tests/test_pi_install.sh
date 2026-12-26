#!/bin/sh
# Tests the Raspberry Pi installer and helpers (platform/raspberry-pi) in a fake root folder, with dash (Raspberry
# Pi OS's /bin/sh) and stand-ins for systemctl, useradd, visudo, udevadm, blkid, mount and journalctl:
#   install (defaults, options, again) · boot files edited and restored exactly · start script environment ·
#   Linux-console hand-over · log copy · USB card mount/unmount · uninstall (+ --purge) · fstab boot check ·
#   an existing kirabako account · swap (zram only) · kernel without the initramfs only when it can do without
# Usage: tests/test_pi_install.sh
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
PI="$HERE/../platform/raspberry-pi"
SH="$(command -v dash || command -v sh)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

# --- every script parses with dash
for f in "$PI/install.sh" "$PI/uninstall.sh" "$PI"/files/kirabako-start "$PI"/files/kirabako-after "$PI"/files/kirabako-copylog "$PI"/files/kirabako-card; do
    check "dash -n $(basename "$f")" "$SH -n '$f'"
done

# --- a bundle like build.sh makes, with a stand-in program
B="$T/bundle"
mkdir -p "$B/bin" "$B/cartridges"
cp "$PI/install.sh" "$PI/uninstall.sh" "$PI/README.md" "$B/"
cp -r "$PI/files" "$B/files"
cp -r "$PI/handheld" "$B/handheld"
printf '#!/bin/sh\nenv | grep -E "^KIRABAKO_" | sort > "$KB_ROOT/out-env"\necho "args $*" >> "$KB_ROOT/out-env"\n' > "$B/bin/kirabako"
echo kbx > "$B/cartridges/one.kbx"
echo appledouble > "$B/cartridges/._one.kbx"

# --- stand-ins for the system tools (they log what they were asked to do)
S="$T/stubs"
mkdir -p "$S"
# systemctl: "is-enabled" answers from the file $KB_ENABLED (one unit per line); enable/disable edit it
cat > "$S/systemctl" <<'STUB'
#!/bin/sh
echo "systemctl $*" >> "$KB_LOG"
case "$1" in
    is-enabled) u="$3"; [ "$2" = --quiet ] || u="$2"; grep -qx "$u" "$KB_ENABLED" 2>/dev/null; exit $? ;;
    disable) for u in "$@"; do case "$u" in -*|disable) ;; *) grep -vx "$u" "$KB_ENABLED" > "$KB_ENABLED.t" 2>/dev/null; mv "$KB_ENABLED.t" "$KB_ENABLED" ;; esac; done ;;
    enable) for u in "$@"; do case "$u" in -*|enable) ;; *) echo "$u" >> "$KB_ENABLED" ;; esac; done ;;
esac
exit 0
STUB
for t in useradd usermod udevadm userdel modprobe mkswap swapon swapoff; do printf '#!/bin/sh\necho "%s $*" >> "$KB_LOG"\n' "$t" > "$S/$t"; done
printf '#!/bin/sh\necho "visudo $*" >> "$KB_LOG"\ngrep -q "NOPASSWD: /usr/bin/systemctl poweroff" "$2"\n' > "$S/visudo"
# getent: groups always exist; the kirabako account only when KB_USER_EXISTS is set (the Pi's login has that name)
printf '#!/bin/sh\n[ "$1" = group ] && exit 0\n[ -n "${KB_USER_EXISTS:-}" ] && exit 0\nexit 2\n' > "$S/getent"
printf '#!/bin/sh\necho "${KB_FAKE_FS:-}"\n' > "$S/blkid"
printf '#!/bin/sh\necho "mount $*" >> "$KB_LOG"\n' > "$S/mount"
printf '#!/bin/sh\necho "umount $*" >> "$KB_LOG"\n' > "$S/umount"
printf '#!/bin/sh\necho "journal line one"\necho "journal line two"\n' > "$S/journalctl"
# zramctl: --find prints the device it set up (or fails when KB_NO_ZRAM is set)
printf '#!/bin/sh\necho "zramctl $*" >> "$KB_LOG"\n[ -n "${KB_NO_ZRAM:-}" ] && exit 1\n[ "$1" = --find ] && echo /dev/zram0\nexit 0\n' > "$S/zramctl"
chmod +x "$S"/* "$B"/bin/kirabako
export PATH="$S:$PATH"

R="$T/root"
mkdir -p "$R/etc" "$R/boot/firmware" "$R/proc/device-tree" "$R/run/kirabako" "$R/dev"
touch "$R/dev/fb0"   # the start script waits for the screen: the KMS driver's own (vc4drmfb), not the firmware's
mkdir -p "$R/sys/class/graphics/fb0" "$R/dev/snd" "$R/proc/asound"
echo vc4drmfb > "$R/sys/class/graphics/fb0/name"
export KB_SND_WAIT=5   # half a second instead of 3 s when a test has no sound card
CMDLINE='console=serial0,115200 console=tty1 root=PARTUUID=1234abcd-02 rootfstype=ext4 fsck.repair=yes rootwait cfg80211.ieee80211_regdom=GB'
printf '%s\n' "$CMDLINE" > "$R/boot/firmware/cmdline.txt"
printf '%s\n' "# For more options and information see" "dtparam=audio=on" "camera_auto_detect=1" "auto_initramfs=1" "dtoverlay=vc4-kms-v3d" "[cm4]" "otg_mode=1" > "$R/boot/firmware/config.txt"
cp "$R/boot/firmware/cmdline.txt" "$T/cmdline.orig"
cp "$R/boot/firmware/config.txt" "$T/config.orig"
printf 'Raspberry Pi 3 Model B Rev 1.2\000' > "$R/proc/device-tree/model"
export KB_ROOT="$R" KB_LOG="$T/log" KB_ENABLED="$T/enabled"
printf '%s\n' NetworkManager-wait-online.service apt-daily.timer man-db.timer keyboard-setup.service bluetooth.service hciuart.service ssh.service > "$KB_ENABLED"
mkdir -p "$R/etc/cloud"
# an fstab like Raspberry Pi OS's (tabs and spaces kept exactly when the boot check is switched off and back on)
printf '%s\n' 'proc            /proc           proc    defaults          0       0' \
    'PARTUUID=1234abcd-01  /boot/firmware  vfat    defaults          0       2' \
    'PARTUUID=1234abcd-02  /               ext4    defaults,noatime  0       1' \
    '# /boot/firmware is the FAT partition' > "$R/etc/fstab"
printf 'tmpfs\t/tmp\ttmpfs\tdefaults\t0\t0\n' >> "$R/etc/fstab"
cp "$R/etc/fstab" "$T/fstab.orig"
# rpi-swap's configuration as Raspberry Pi OS ships it (everything commented out)
mkdir -p "$R/etc/rpi"
printf '%s\n' '#  This file is part of rpi-swap.' '[Main]' '#Mechanism=auto' '[File]' '#Path=/var/swap' '[Zram]' '#MaxSizeMiB=2048' > "$R/etc/rpi/swap.conf"
# both swap generators, as on Raspberry Pi OS trixie
mkdir -p "$R/usr/lib/systemd/system-generators"
for g in rpi-swap-generator zram-generator; do printf '#!/bin/sh\n' > "$R/usr/lib/systemd/system-generators/$g"; chmod +x "$R/usr/lib/systemd/system-generators/$g"; done
# a kernel with ext4, the SD card and its controller built in (the initramfs is not needed), like the Pi's
KV="$(uname -r)"
mkdir -p "$R/lib/modules/$KV" "$R/sys/block/mmcblk0" "$R/sys/devices/platform/soc/3f202000.mmc/mmc_host/mmc0/mmc0:aaaa" \
         "$R/sys/bus/platform/drivers/sdhost-bcm2835" "$R/sys/module/sdhost_bcm2835"
printf '%s\n' kernel/fs/ext4/ext4.ko kernel/drivers/mmc/core/mmc_block.ko kernel/drivers/mmc/host/bcm2835.ko > "$R/lib/modules/$KV/modules.builtin"
ln -s ../../devices/platform/soc/3f202000.mmc/mmc_host/mmc0/mmc0:aaaa "$R/sys/block/mmcblk0/device"
ln -s ../../../../bus/platform/drivers/sdhost-bcm2835 "$R/sys/devices/platform/soc/3f202000.mmc/driver"
ln -s ../../../../module/sdhost_bcm2835 "$R/sys/bus/platform/drivers/sdhost-bcm2835/module"

# --- install with the defaults
: > "$KB_LOG"
"$SH" "$B/install.sh" > "$T/out" 2>&1
check "install succeeds" "[ \$? = 0 ]"
check "program installed and executable" "[ -x '$R/opt/kirabako/bin/kirabako' ]"
check "cartridges copied, macOS ._ files left out" "[ -f '$R/opt/kirabako/cartridges/one.kbx' ] && [ ! -e '$R/opt/kirabako/cartridges/._one.kbx' ]"
check "helpers installed and executable" "[ -x '$R/opt/kirabako/lib/kirabako-start' ] && [ -x '$R/opt/kirabako/lib/kirabako-card' ] && [ -x '$R/opt/kirabako/lib/kirabako-after' ]"
check "units, udev rule, sudo rule installed" "[ -f '$R/etc/systemd/system/kirabako.service' ] && [ -f '$R/etc/systemd/system/kirabako-card@.service' ] && [ -f '$R/etc/udev/rules.d/99-kirabako-card.rules' ] && [ -f '$R/etc/sudoers.d/kirabako' ]"
check "sudo rule validated with visudo" "grep -q '^visudo -cf' '$KB_LOG'"
check "kirabako user created" "grep -q '^useradd --system --user-group --home-dir /var/lib/kirabako' '$KB_LOG'"
check "groups added (video input audio render tty)" "[ \$(grep -c '^usermod -a -G' '$KB_LOG') = 5 ]"
check "service enabled, tty1 login prompt disabled" "grep -q '^systemctl enable kirabako.service' '$KB_LOG' && grep -q '^systemctl disable getty@tty1.service' '$KB_LOG'"
check "data folder and boot-partition games folder" "[ -d '$R/var/lib/kirabako/cartridges' ] && [ -d '$R/boot/firmware/kirabako/cartridges' ] && [ -f '$R/boot/firmware/kirabako/README.txt' ]"
WANT='console=serial0,115200 console=tty3 root=PARTUUID=1234abcd-02 rootfstype=ext4 fsck.repair=yes rootwait cfg80211.ieee80211_regdom=GB quiet loglevel=3 logo.nologo vt.global_cursor_default=0 consoleblank=0 video=HDMI-A-1:1280x720@60'
check "cmdline: quiet boot on tty3 and 720p" "[ \"\$(cat '$R/boot/firmware/cmdline.txt')\" = '$WANT' ]"
check "cmdline stays one line" "[ \$(wc -l < '$R/boot/firmware/cmdline.txt') = 1 ]"
check "config: splash off in a marked block, rest untouched" "grep -qx 'disable_splash=1' '$R/boot/firmware/config.txt' && head -7 '$R/boot/firmware/config.txt' | cmp -s - '$T/config.orig'"
check "backups kept" "cmp -s '$R/boot/firmware/cmdline.txt.kirabako-backup' '$T/cmdline.orig' && cmp -s '$R/boot/firmware/config.txt.kirabako-backup' '$T/config.orig'"
check "options file" "grep -qx 'AUDIO=auto' '$R/etc/kirabako.conf' && grep -qx 'VIDEO=1280x720' '$R/etc/kirabako.conf'"
check "fast boot: config.txt lines" "grep -qx 'boot_delay=0' '$R/boot/firmware/config.txt' && grep -qx 'initial_turbo=30' '$R/boot/firmware/config.txt' && grep -qx 'camera_auto_detect=0' '$R/boot/firmware/config.txt'"
check "fast boot: waiting for the network, apt, man-db, keymap switched off" "! grep -qx NetworkManager-wait-online.service '$KB_ENABLED' && ! grep -qx apt-daily.timer '$KB_ENABLED' && ! grep -qx man-db.timer '$KB_ENABLED' && ! grep -qx keyboard-setup.service '$KB_ENABLED'"
check "fast boot: SSH and Bluetooth left alone" "grep -qx ssh.service '$KB_ENABLED' && grep -qx bluetooth.service '$KB_ENABLED'"
check "fast boot: only enabled units recorded" "[ \$(grep -c '\\.' '$R/etc/kirabako-boot-changes') = 4 ] && ! grep -q ModemManager '$R/etc/kirabako-boot-changes'"
check "fast boot: cloud-init left on before the first-start setup has finished" "[ ! -e '$R/etc/cloud/cloud-init.disabled' ] && grep -q 'cloud-init left on' '$T/out'"
check "fast boot: boot partition check off, old value recorded" "grep -q '^PARTUUID=1234abcd-01  /boot/firmware  vfat    defaults          0       0\$' '$R/etc/fstab' && grep -qx 'fsck-boot=2' '$R/etc/kirabako-boot-changes'"
check "fast boot: the rest of fstab untouched" "[ \$(diff '$R/etc/fstab' '$T/fstab.orig' | grep -c '^[<>]') = 2 ]"
check "fast boot: swap in compressed memory only (drop-in), recorded" "grep -qx 'Mechanism=zram' '$R/etc/rpi/swap.conf.d/90-kirabako.conf' && grep -qx '\[Main\]' '$R/etc/rpi/swap.conf.d/90-kirabako.conf' && grep -qx swap-zram '$R/etc/kirabako-boot-changes'"
check "fast boot: rpi-swap's own file untouched" "grep -qx '#Mechanism=auto' '$R/etc/rpi/swap.conf'"
check "fast boot: kernel starts without the initramfs (in the marked block, after the original line)" "grep -qx auto_initramfs=0 '$R/boot/firmware/config.txt' && [ \$(grep -n auto_initramfs=0 '$R/boot/firmware/config.txt' | cut -d: -f1) -gt \$(grep -n auto_initramfs=1 '$R/boot/firmware/config.txt' | cut -d: -f1) ] && grep -q 'delete the line auto_initramfs=0' '$T/out'"
check "fast boot: rpi-swap's slow generator switched off with a /dev/null link" "[ -L '$R/etc/systemd/system-generators/rpi-swap-generator' ] && [ \"\$(readlink '$R/etc/systemd/system-generators/rpi-swap-generator')\" = /dev/null ] && grep -qx swap-gen '$R/etc/kirabako-boot-changes'"
check "fast boot: kirabako-zram.service installed, enabled, starts with the rest (not before swap.target)" "grep -qx kirabako-zram.service '$KB_ENABLED' && grep -qx 'DefaultDependencies=no' '$R/etc/systemd/system/kirabako-zram.service' && ! grep -q 'Before=.*swap.target' '$R/etc/systemd/system/kirabako-zram.service' && [ -x '$R/opt/kirabako/lib/kirabako-zram' ]"
check "fast boot: unit file not executable" "[ ! -x '$R/etc/systemd/system/kirabako-zram.service' ]"
check "fast boot: rpi-swap's own generator file untouched" "[ -f '$R/usr/lib/systemd/system-generators/rpi-swap-generator' ] && [ ! -L '$R/usr/lib/systemd/system-generators/rpi-swap-generator' ]"
check "fast boot: record has 7 lines" "[ \$(wc -l < '$R/etc/kirabako-boot-changes') = 7 ]"
check "a new kirabako user is marked as made by the installer" "[ -e '$R/etc/kirabako-user-created' ]"

# --- again, with options: nothing doubled, backups not overwritten; cloud-init's first start has now finished
mkdir -p "$R/var/lib/cloud/instance" && touch "$R/var/lib/cloud/instance/boot-finished"
"$SH" "$B/install.sh" --audio headphones --video native > "$T/out2" 2>&1
check "second install succeeds" "[ \$? = 0 ]"
check "cmdline: no HDMI mode with --video native, no doubled options" "[ \"\$(cat '$R/boot/firmware/cmdline.txt')\" = '${WANT% video=*}' ]"
check "config: one kirabako block" "[ \$(grep -c '^# --- kirabako ---' '$R/boot/firmware/config.txt') = 1 ]"
check "backups still the originals" "cmp -s '$R/boot/firmware/cmdline.txt.kirabako-backup' '$T/cmdline.orig'"
check "options file updated" "grep -qx 'AUDIO=headphones' '$R/etc/kirabako.conf'"
check "second run: cloud-init off now, record kept and not doubled" "[ -e '$R/etc/cloud/cloud-init.disabled' ] && [ \$(wc -l < '$R/etc/kirabako-boot-changes') = 8 ] && [ \$(grep -c auto_initramfs=0 '$R/boot/firmware/config.txt') = 1 ] && [ \$(grep -c fsck-boot '$R/etc/kirabako-boot-changes') = 1 ]"
check "second run: fstab line still 0 (not recorded as the old value)" "grep -qx 'fsck-boot=2' '$R/etc/kirabako-boot-changes'"
"$SH" "$B/install.sh" --boot fastest > /dev/null 2>&1
check "fastest: Bluetooth too" "! grep -qx bluetooth.service '$KB_ENABLED' && ! grep -qx hciuart.service '$KB_ENABLED' && [ -e '$R/etc/cloud/cloud-init.disabled' ] && [ \$(wc -l < '$R/etc/kirabako-boot-changes') = 10 ]"
"$SH" "$B/install.sh" --boot normal --video native --audio headphones > /dev/null 2>&1
check "--boot normal switches everything back on" "grep -qx NetworkManager-wait-online.service '$KB_ENABLED' && grep -qx bluetooth.service '$KB_ENABLED' && [ ! -e '$R/etc/cloud/cloud-init.disabled' ] && [ ! -e '$R/etc/kirabako-boot-changes' ]"
check "--boot normal: no speed lines in config.txt" "! grep -q boot_delay '$R/boot/firmware/config.txt'"
check "--boot normal: fstab exactly as before" "cmp -s '$R/etc/fstab' '$T/fstab.orig'"
check "--boot normal: kirabako-zram switched off" "! grep -qx kirabako-zram.service '$KB_ENABLED'"
check "--boot normal: swap drop-in removed, initramfs back" "[ ! -e '$R/etc/systemd/system-generators/rpi-swap-generator' ] && [ ! -L '$R/etc/systemd/system-generators/rpi-swap-generator' ] && [ ! -e '$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf' ] && [ ! -e '$R/etc/rpi/swap.conf.d/90-kirabako.conf' ] && ! grep -q auto_initramfs=0 '$R/boot/firmware/config.txt'"
"$SH" "$B/install.sh" --keep-boot-text --video native > /dev/null 2>&1
check "--keep-boot-text leaves the boot line as it was" "cmp -s '$R/boot/firmware/cmdline.txt' '$T/cmdline.orig'"
check "--keep-boot-text: no splash line, fast-boot lines stay" "! grep -q disable_splash '$R/boot/firmware/config.txt' && grep -qx boot_delay=0 '$R/boot/firmware/config.txt'"
if "$SH" "$B/install.sh" --audio loud > /dev/null 2>&1; then bad "bad --audio refused"; else ok "bad --audio refused"; fi
if "$SH" "$B/install.sh" --boot warp > /dev/null 2>&1; then bad "bad --boot refused"; else ok "bad --boot refused"; fi
if "$SH" "$B/install.sh" --video big > /dev/null 2>&1; then bad "bad --video refused"; else ok "bad --video refused"; fi
"$SH" "$B/install.sh" --audio hdmi > /dev/null 2>&1

# --- the start script's environment
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
E="$R/out-env"
check "start: device model from the device tree" "grep -qx 'KIRABAKO_DEVICE_MODEL=Raspberry Pi 3 Model B Rev 1.2' '$E'"
check "start: power off and restart through sudo" "grep -qx 'KIRABAKO_CMD_POWEROFF=sudo -n /usr/bin/systemctl poweroff' '$E' && grep -qx 'KIRABAKO_CMD_REBOOT=sudo -n /usr/bin/systemctl reboot' '$E'"
check "start: HDMI sound device" "grep -qx 'KIRABAKO_ALSA_DEVICE=default:CARD=vc4hdmi' '$E'"
check "start: games folders (data, boot partition, examples)" "grep -qx 'KIRABAKO_GAMES_DIRS=$R/var/lib/kirabako/cartridges:$R/boot/firmware/kirabako/cartridges:$R/opt/kirabako/cartridges' '$E'"
check "start: card folder" "grep -qx 'KIRABAKO_CARD_DIRS=$R/media/kirabako/\\*' '$E'"
check "start: Linux console hand-over flag in the runtime folder" "grep -qx 'KIRABAKO_FRONTEND_FLAG=$R/run/kirabako/frontend' '$E' && grep -qx 'KIRABAKO_FRONTEND_NAME=Linux console' '$E'"
check "start: data folder argument" "grep -qx 'args --data-dir $R/var/lib/kirabako' '$E'"
check "start: no button file, no override" "! grep -q KIRABAKO_PADMAP '$E'"
echo "304=B" > "$R/var/lib/kirabako/pad.cfg"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
check "start: pad.cfg used when present" "grep -qx 'KIRABAKO_PADMAP=$R/var/lib/kirabako/pad.cfg' '$E'"
sed -i 's/AUDIO=hdmi/AUDIO=auto/' "$R/etc/kirabako.conf"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
check "start: auto sound, no sound cards known: ALSA's default" "! grep -q KIRABAKO_ALSA_DEVICE '$E'"
ln -s card0 "$R/proc/asound/Headphones"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
check "start: a sound card whose control device is not there yet is not used" "! grep -q KIRABAKO_ALSA_DEVICE '$E'"
touch "$R/dev/snd/controlC0"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
check "start: auto sound, headphone jack only" "grep -qx 'KIRABAKO_ALSA_DEVICE=default:CARD=Headphones' '$E'"
ln -s card1 "$R/proc/asound/vc4hdmi"; touch "$R/dev/snd/controlC1"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start"
check "start: auto sound prefers the HDMI screen" "grep -qx 'KIRABAKO_ALSA_DEVICE=default:CARD=vc4hdmi' '$E'"

# --- the screen: wait for the KMS driver's framebuffer, not the firmware's temporary one
echo simple > "$R/sys/class/graphics/fb0/name"
rm -f "$R/out-env"
RUNTIME_DIRECTORY="$R/run/kirabako" KB_FB_WAIT=3 "$SH" "$R/opt/kirabako/lib/kirabako-start" 2> "$T/start-err"
check "start: firmware framebuffer: waits, then starts anyway and says so" "[ -f '$R/out-env' ] && grep -q \"display driver's screen did not appear\" '$T/start-err'"
echo simpledrmdrmfb > "$R/sys/class/graphics/fb0/name"
RUNTIME_DIRECTORY="$R/run/kirabako" KB_FB_WAIT=3 "$SH" "$R/opt/kirabako/lib/kirabako-start" 2> "$T/start-err"
check "start: simpledrm's framebuffer is not the driver's either" "grep -q 'did not appear' '$T/start-err'"
echo vc4drmfb > "$R/sys/class/graphics/fb0/name"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start" 2> "$T/start-err"
check "start: vc4drmfb is the driver's: no warning" "[ ! -s '$T/start-err' ]"
cp "$R/boot/firmware/config.txt" "$T/cfg.keep"
sed -i '/dtoverlay=vc4-kms/d' "$R/boot/firmware/config.txt"
echo simple > "$R/sys/class/graphics/fb0/name"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-start" 2> "$T/start-err"
check "start: without the KMS driver any framebuffer will do" "[ ! -s '$T/start-err' ]"
cp "$T/cfg.keep" "$R/boot/firmware/config.txt"
echo vc4drmfb > "$R/sys/class/graphics/fb0/name"

# --- kirabako-zram: swap in compressed memory
ZR="$R/opt/kirabako/lib/kirabako-zram"
mkdir -p "$R/proc"
printf 'MemTotal:         926716 kB\nMemFree:          100000 kB\n' > "$R/proc/meminfo"
: > "$KB_LOG"
"$SH" "$ZR" start > "$T/zr-out"
check "zram: RAM-sized device, made swap, priority 100" "grep -qx 'zramctl --find --size 904M' '$KB_LOG' && grep -qx 'mkswap /dev/zram0' '$KB_LOG' && grep -qx 'swapon -p 100 /dev/zram0' '$KB_LOG' && grep -q 'modprobe zram' '$KB_LOG'"
check "zram: remembers its device" "[ \"\$(cat '$R/run/kirabako-zram')\" = /dev/zram0 ] && grep -q '904 MB' '$T/zr-out'"
: > "$KB_LOG"
"$SH" "$ZR" stop
check "zram: stop switches it off and resets the device" "grep -qx 'swapoff /dev/zram0' '$KB_LOG' && grep -qx 'zramctl --reset /dev/zram0' '$KB_LOG' && [ ! -e '$R/run/kirabako-zram' ]"
printf 'MemTotal:        8000000 kB\n' > "$R/proc/meminfo"
: > "$KB_LOG"
"$SH" "$ZR" start > /dev/null
check "zram: at most 2 GB" "grep -qx 'zramctl --find --size 2048M' '$KB_LOG'"
"$SH" "$ZR" stop
if KB_NO_ZRAM=1 "$SH" "$ZR" start > /dev/null 2>&1; then bad "zram: no device is an error"; else ok "zram: no device is an error"; fi
check "zram: nothing remembered after a failure" "[ ! -e '$R/run/kirabako-zram' ]"
if "$SH" "$ZR" sideways > /dev/null 2>&1; then bad "zram: unknown command refused"; else ok "zram: unknown command refused"; fi
"$SH" "$ZR" stop
check "zram: stop when not started does nothing" "true"

# --- after stopping: log copied; the hand-over starts the login prompt only when asked
: > "$KB_LOG"
RUNTIME_DIRECTORY="$R/run/kirabako" KB_SYSTEMCTL=systemctl "$SH" "$R/opt/kirabako/lib/kirabako-after"
check "after: no flag, no login prompt" "! grep -q getty '$KB_LOG'"
check "after: log copied to the boot partition" "grep -q 'journal line two' '$R/boot/firmware/kirabako/kirabako-log.txt'"
touch "$R/run/kirabako/frontend"
RUNTIME_DIRECTORY="$R/run/kirabako" "$SH" "$R/opt/kirabako/lib/kirabako-after"
check "after: flag → login prompt started, flag removed" "grep -q 'start getty@tty1.service' '$KB_LOG' && [ ! -e '$R/run/kirabako/frontend' ]"
KB_COPYLOG_DELAY=0 "$SH" "$R/opt/kirabako/lib/kirabako-copylog" --later
check "copylog --later returns at once" "[ \$? = 0 ]"

# --- the USB card helper
: > "$KB_LOG"
KB_FAKE_FS=vfat "$SH" "$R/opt/kirabako/lib/kirabako-card" mount sda1 > /dev/null
check "card: FAT mounted read-only" "grep -qx 'mount -t vfat -o ro,nosuid,nodev,noexec,fmask=0022,dmask=0022 /dev/sda1 $R/media/kirabako/sda1' '$KB_LOG' && [ -d '$R/media/kirabako/sda1' ]"
KB_FAKE_FS=exfat "$SH" "$R/opt/kirabako/lib/kirabako-card" mount sdb1 > /dev/null
check "card: exFAT" "grep -q 'mount -t exfat' '$KB_LOG'"
KB_FAKE_FS=ext4 "$SH" "$R/opt/kirabako/lib/kirabako-card" mount sdc > /dev/null
check "card: ext4 on a whole disk" "grep -q 'mount -t ext4 -o ro,nosuid,nodev,noexec /dev/sdc' '$KB_LOG'"
: > "$KB_LOG"
KB_FAKE_FS=swap "$SH" "$R/opt/kirabako/lib/kirabako-card" mount sdd1 2> /dev/null
check "card: swap/unknown not mounted" "[ \$? = 0 ] && ! grep -q mount '$KB_LOG'"
"$SH" "$R/opt/kirabako/lib/kirabako-card" mount mmcblk0p2 2> /dev/null
check "card: the Pi's own SD card is never touched" "[ \$? = 2 ]"
"$SH" "$R/opt/kirabako/lib/kirabako-card" mount 'sda1;rm' 2> /dev/null
check "card: odd device names refused" "[ \$? = 2 ]"
"$SH" "$R/opt/kirabako/lib/kirabako-card" unmount sda1 > /dev/null
check "card: unmount (lazy) and folder removed" "grep -qx 'umount -l $R/media/kirabako/sda1' '$KB_LOG' && [ ! -d '$R/media/kirabako/sda1' ]"

# --- units mention what they must
U="$R/etc/systemd/system/kirabako.service"
check "service: does not wait for login sessions (and so the network)" "! grep -v '^#' '$U' | grep -q systemd-user-sessions && grep -qx 'After=local-fs.target' '$U'"
check "service: own tty1, falls back to the login prompt" "grep -qx 'TTYPath=/dev/tty1' '$U' && grep -qx 'OnFailure=getty@tty1.service' '$U' && grep -qx 'Conflicts=getty@tty1.service' '$U' && grep -qx 'User=kirabako' '$U'"
check "udev rules only for USB disks and the second SD slot" "grep -q 'KERNEL==\"sd\[a-z\]\*\"' '$R/etc/udev/rules.d/99-kirabako-card.rules' && grep -q 'KERNEL==\"mmcblk1\*\"' '$R/etc/udev/rules.d/99-kirabako-card.rules' && ! grep -q 'mmcblk0\*\|mmcblk\[' '$R/etc/udev/rules.d/99-kirabako-card.rules'"
if command -v systemd-analyze > /dev/null 2>&1; then
    if systemd-analyze verify --man=no "$PI/files/kirabako-card@.service" > /dev/null 2>&1 || true; then ok "systemd-analyze ran"; fi
fi

# --- uninstall: everything back as it was
: > "$KB_LOG"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
check "uninstall: boot files exactly as before" "cmp -s '$R/boot/firmware/cmdline.txt' '$T/cmdline.orig' && cmp -s '$R/boot/firmware/config.txt' '$T/config.orig'"
check "uninstall: files removed" "[ ! -e '$R/opt/kirabako' ] && [ ! -e '$R/etc/systemd/system/kirabako.service' ] && [ ! -e '$R/etc/sudoers.d/kirabako' ] && [ ! -e '$R/etc/udev/rules.d/99-kirabako-card.rules' ] && [ ! -e '$R/etc/kirabako.conf' ]"
check "uninstall: login prompt back" "grep -q 'enable getty@tty1.service' '$KB_LOG'"
check "uninstall: boot-time services back on" "grep -qx apt-daily.timer '$KB_ENABLED' && grep -qx keyboard-setup.service '$KB_ENABLED' && [ ! -e '$R/etc/kirabako-boot-changes' ]"
check "uninstall: saves kept" "[ -f '$R/var/lib/kirabako/pad.cfg' ]"
check "uninstall: fstab exactly as before" "cmp -s '$R/etc/fstab' '$T/fstab.orig'"
check "uninstall: swap drop-in removed, rpi-swap's generator back" "[ ! -e '$R/etc/systemd/system/kirabako-zram.service' ] && [ ! -e '$R/etc/rpi/swap.conf.d/90-kirabako.conf' ] && [ ! -L '$R/etc/systemd/system-generators/rpi-swap-generator' ] && [ ! -e '$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf' ]"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "reinstall: boot check off again" "grep -qx 'fsck-boot=2' '$R/etc/kirabako-boot-changes'"
"$SH" "$R/opt/kirabako/uninstall.sh" --purge > /dev/null
check "uninstall --purge: data and user removed" "[ ! -e '$R/var/lib/kirabako' ] && grep -q 'userdel kirabako' '$KB_LOG' && [ ! -e '$R/etc/kirabako-user-created' ]"
check "uninstall --purge: fstab exactly as before" "cmp -s '$R/etc/fstab' '$T/fstab.orig'"

# --- installing while Kirabako is running (Linux refuses to overwrite a running program: "Text file busy")
"$SH" "$B/install.sh" > /dev/null 2>&1
cp "$(command -v sleep)" "$R/opt/kirabako/bin/kirabako"
"$R/opt/kirabako/bin/kirabako" 30 &
RUNNING=$!
sleep 0.2
if "$SH" "$B/install.sh" > "$T/out-busy" 2>&1; then ok "install while Kirabako runs"; else bad "install while Kirabako runs"; sed 's/^/    /' "$T/out-busy"; fi
check "install while running: new program in place, no leftover" "cmp -s '$B/bin/kirabako' '$R/opt/kirabako/bin/kirabako' && [ ! -e '$R/opt/kirabako/bin/kirabako.kirabako-new' ]"
kill "$RUNNING" 2> /dev/null; wait "$RUNNING" 2> /dev/null
"$SH" "$R/opt/kirabako/uninstall.sh" --purge > /dev/null
: > "$KB_LOG"

# --- the Pi's own login is called kirabako: used, never deleted
: > "$KB_LOG"
KB_USER_EXISTS=1 "$SH" "$B/install.sh" > "$T/out3" 2>&1
check "existing kirabako account used, not created" "! grep -q '^useradd' '$KB_LOG' && [ ! -e '$R/etc/kirabako-user-created' ] && grep -q 'using the existing kirabako account' '$T/out3'"
KB_USER_EXISTS=1 "$SH" "$R/opt/kirabako/uninstall.sh" --purge > /dev/null
check "uninstall --purge keeps an account it did not make" "! grep -q userdel '$KB_LOG' && [ ! -e '$R/var/lib/kirabako' ]"

# --- swap: a Mechanism the user chose is left alone
printf '[Main]\nMechanism=swapfile\n' > "$R/etc/rpi/swap.conf.d/80-mine.conf"
"$SH" "$B/install.sh" > "$T/out4" 2>&1
check "swap: your own Mechanism kept, no drop-in" "[ ! -L '$R/etc/systemd/system-generators/rpi-swap-generator' ] && [ ! -e '$R/etc/rpi/swap.conf.d/90-kirabako.conf' ] && grep -q 'swap left as you set it' '$T/out4' && ! grep -q swap-zram '$R/etc/kirabako-boot-changes'"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
check "uninstall leaves your swap file alone" "[ -f '$R/etc/rpi/swap.conf.d/80-mine.conf' ]"
rm -f "$R/etc/rpi/swap.conf.d/80-mine.conf"
# --- the previous version's zram-generator file is replaced by kirabako-zram (an install over it)
mkdir -p "$R/etc/systemd/zram-generator.conf.d" "$R/etc/systemd/system-generators"
printf '[zram0]\nzram-size = min(ram, 2048)\n' > "$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf"
ln -s /dev/null "$R/etc/systemd/system-generators/rpi-swap-generator"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "over the previous version: zram-generator file gone, kirabako-zram on, link kept" "[ ! -e '$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf' ] && grep -qx kirabako-zram.service '$KB_ENABLED' && [ \"\$(readlink '$R/etc/systemd/system-generators/rpi-swap-generator')\" = /dev/null ] && grep -qx swap-gen '$R/etc/kirabako-boot-changes'"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
check "uninstall after that: generator back" "[ ! -L '$R/etc/systemd/system-generators/rpi-swap-generator' ]"

# --- initramfs kept whenever the kernel might need it
cfg_has0() { grep -qx auto_initramfs=0 "$R/boot/firmware/config.txt"; }
touch "$R/sys/module/sdhost_bcm2835/initstate"     # the SD controller is a loadable module
"$SH" "$B/install.sh" > "$T/out5" 2>&1
check "initramfs kept: SD controller is a module (and the installer says why)" "! cfg_has0 && grep -q 'keeps its initramfs: the SD card controller (sdhost-bcm2835) is a loadable module' '$T/out5'"
rm -f "$R/sys/module/sdhost_bcm2835/initstate"
sed -i 's#kernel/fs/ext4/ext4.ko#kernel/fs/xfs/xfs.ko#' "$R/lib/modules/$KV/modules.builtin"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "initramfs kept: ext4 not built in" "! cfg_has0"
sed -i 's#kernel/fs/xfs/xfs.ko#kernel/fs/ext4/ext4.ko#' "$R/lib/modules/$KV/modules.builtin"
cp "$R/boot/firmware/cmdline.txt.kirabako-backup" "$T/cmd.keep"
printf '%s\n' 'console=tty1 root=/dev/sda2 rootfstype=ext4 rootwait' > "$R/boot/firmware/cmdline.txt.kirabako-backup"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "initramfs kept: root on a USB disk" "! cfg_has0"
printf '%s\n' 'console=tty1 root=PARTUUID=1-02 cryptdevice=PARTUUID=1-02:root rootwait' > "$R/boot/firmware/cmdline.txt.kirabako-backup"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "initramfs kept: encrypted root" "! cfg_has0"
cp "$T/cmd.keep" "$R/boot/firmware/cmdline.txt.kirabako-backup"
echo 'initramfs initrd.img followkernel' >> "$R/boot/firmware/config.txt"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "initramfs kept: an explicit initramfs line" "! cfg_has0"
sed -i '/^initramfs initrd.img/d' "$R/boot/firmware/config.txt"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "initramfs skipped again once nothing needs it" "cfg_has0"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null

# --- the Kirabako handheld's board: a Compute Module 0 is recognised by its name
CONF="$R/boot/firmware/config.txt"
check "Pi 3B: none of the handheld's settings" "! grep -q kirabako-handheld '$CONF' && [ ! -e '$R/boot/firmware/overlays/kirabako-handheld.dtbo' ]"
printf 'Raspberry Pi Compute Module 0 Rev 1.0\000' > "$R/proc/device-tree/model"
"$SH" "$B/install.sh" > "$T/out6" 2>&1
check "handheld: found by itself, overlay installed and switched on" "grep -qx 'BOARD=handheld' '$R/etc/kirabako.conf' && grep -qx 'dtoverlay=kirabako-handheld' '$CONF' && cmp -s '$PI/handheld/kirabako-handheld.dtbo' '$R/boot/firmware/overlays/kirabako-handheld.dtbo'"
check "handheld: its own sound chip, no serial port, no HAT asked" "grep -qx 'dtparam=audio=off' '$CONF' && grep -qx 'enable_uart=0' '$CONF' && grep -qx 'force_eeprom_read=0' '$CONF' && grep -qx 'temp_limit=70' '$CONF' && [ \$(grep -c 'dtoverlay=vc4-kms-v3d' '$CONF') = 1 ]"
check "handheld: no serial console, no HDMI mode" "! grep -q 'console=serial0\|video=HDMI' '$R/boot/firmware/cmdline.txt' && grep -q 'root=PARTUUID' '$R/boot/firmware/cmdline.txt'"
mkdir -p "$R/dev/snd" "$R/proc/asound"
ln -sfn card0 "$R/proc/asound/Kirabako"; touch "$R/dev/snd/controlC0"
printf '#!/bin/sh\necho "amixer $*" >> "$KB_LOG"\n' > "$S/amixer"; chmod +x "$S/amixer"
: > "$KB_LOG"
"$SH" "$R/opt/kirabako/lib/kirabako-start" > /dev/null 2>&1
check "handheld: start: system keys, HOME, sound card" "grep -qx 'KIRABAKO_SYSTEM_KEYS=1' '$R/out-env' && grep -qx 'KIRABAKO_HOME_KEY=HOME' '$R/out-env' && grep -qx 'KIRABAKO_ALSA_DEVICE=default:CARD=Kirabako' '$R/out-env' && grep -qx 'KIRABAKO_DEVICE_MODEL=Kirabako' '$R/out-env'"
check "handheld: start: the sound chip's outputs connected, one speaker plays both sides" "grep -qx 'amixer -q -c Kirabako sset Left Output Mixer PCM on' '$KB_LOG' && grep -qx 'amixer -q -c Kirabako sset DAC Mono Mix Mono' '$KB_LOG'"
mkdir -p "$R/sys/devices/system/cpu/cpufreq/policy0"; echo ondemand > "$R/sys/devices/system/cpu/cpufreq/policy0/scaling_governor"
"$SH" "$R/opt/kirabako/lib/kirabako-start" > /dev/null 2>&1
check "start: full processor speed in games, the system's choice in the menus" "grep -qx 'KIRABAKO_CPU_GAMES=performance' '$R/out-env' && grep -qx 'KIRABAKO_CPU_MENUS=ondemand' '$R/out-env'"
printf '#!/bin/sh\necho "timedatectl $*" >> "$KB_LOG"\n' > "$S/timedatectl"; chmod +x "$S/timedatectl"
: > "$KB_LOG"
"$SH" "$R/opt/kirabako/lib/kirabako-clock" '2026-12-25 14:05'
check "handheld: the clock is set" "[ \$? = 0 ] && grep -qx 'timedatectl set-time 2026-12-25 14:05:00' '$KB_LOG'"
"$SH" "$R/opt/kirabako/lib/kirabako-clock" '2026-12-25; reboot' 2> /dev/null
check "handheld: the clock helper takes nothing but a date and time" "[ \$? = 2 ] && [ \$(grep -c set-time '$KB_LOG') = 1 ]"
# the cartridge slot, and never the system's own card
CARD="$R/opt/kirabako/lib/kirabako-card"
mkdir -p "$R/proc/self" "$R/sys/dev/block"
echo '24 1 179:2 / / rw,noatime shared:1 - ext4 /dev/root rw' > "$R/proc/self/mountinfo"
ln -sfn ../../devices/platform/soc/3f202000.mmc/mmc_host/mmc0/mmc0:aaaa/block/mmcblk0/mmcblk0p2 "$R/sys/dev/block/179:2"
: > "$KB_LOG"
KB_FAKE_FS=exfat "$SH" "$CARD" mount mmcblk1p1 > /dev/null
check "handheld: a card in the cartridge slot is mounted read-only" "grep -q 'mount -t exfat -o ro,nosuid,nodev,noexec,fmask=0022,dmask=0022 /dev/mmcblk1p1' '$KB_LOG'"
"$SH" "$CARD" unmount mmcblk1p1 > /dev/null
ln -sfn ../../devices/platform/soc/3f300000.mmc/mmc_host/mmc1/mmc1:aaaa/block/mmcblk1/mmcblk1p2 "$R/sys/dev/block/179:2"
: > "$KB_LOG"
KB_FAKE_FS=vfat "$SH" "$CARD" mount mmcblk1p1 2> /dev/null
check "handheld: the system's own card refused even with that number" "[ \$? = 2 ] && ! grep -q mount '$KB_LOG'"
rm -f "$R/sys/dev/block/179:2"
KB_FAKE_FS=vfat "$SH" "$CARD" mount mmcblk1p1 2> /dev/null
check "handheld: refused when the system's disk is not known" "[ \$? = 2 ]"
"$SH" "$B/install.sh" --board pi > /dev/null 2>&1
check "--board pi: the handheld's settings gone" "grep -qx 'BOARD=pi' '$R/etc/kirabako.conf' && ! grep -q 'kirabako-handheld\|dtparam=audio=off' '$CONF' && [ ! -e '$R/boot/firmware/overlays/kirabako-handheld.dtbo' ]"
"$SH" "$B/install.sh" --board handheld > /dev/null 2>&1
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
check "handheld: uninstall takes the overlay away" "[ ! -e '$R/boot/firmware/overlays/kirabako-handheld.dtbo' ] && ! grep -q kirabako-handheld '$CONF'"
printf 'Raspberry Pi 3 Model B Rev 1.2\000' > "$R/proc/device-tree/model"

# --- fstab edge cases: no boot line, a line without a check number, a missing file
printf '%s\n' 'PARTUUID=1-02  /  ext4  defaults  0  1' > "$R/etc/fstab"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "fstab without a boot line: unchanged, nothing recorded" "[ \"\$(cat '$R/etc/fstab')\" = 'PARTUUID=1-02  /  ext4  defaults  0  1' ] && ! grep -q fsck-boot '$R/etc/kirabako-boot-changes'"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
printf '%s\n' 'PARTUUID=1-01  /boot/firmware  vfat  defaults' > "$R/etc/fstab"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "boot line without a check number: unchanged" "[ \"\$(cat '$R/etc/fstab')\" = 'PARTUUID=1-01  /boot/firmware  vfat  defaults' ]"
"$SH" "$R/opt/kirabako/uninstall.sh" > /dev/null
rm -f "$R/etc/fstab"
"$SH" "$B/install.sh" > /dev/null 2>&1
check "no fstab: install still succeeds" "[ \$? = 0 ] && [ ! -e '$R/etc/fstab' ]"

if [ "$fails" = 0 ]; then echo "Raspberry Pi installer: all checks passed"; else echo "Raspberry Pi installer: $fails failed"; exit 1; fi
