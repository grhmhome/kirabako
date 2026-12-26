#!/bin/sh
# Removes Kirabako from this Raspberry Pi and puts the boot settings back as they were before install.sh.
#   sudo sh uninstall.sh [--purge]      --purge also deletes saves, settings and installed cartridges
#                                       (/var/lib/kirabako) and the kirabako user, if install.sh made it
set -eu
R="${KB_ROOT:-}"
PURGE=no
[ "${1:-}" = "--purge" ] && PURGE=yes
if [ -z "$R" ] && [ "$(id -u)" != 0 ]; then echo "Run it with sudo: sudo sh $0"; exit 1; fi
systemctl disable --now kirabako.service > /dev/null 2>&1 || true
systemctl disable --now kirabako-zram.service > /dev/null 2>&1 || true
# services install.sh switched off for a faster boot come back on
REC="$R/etc/kirabako-boot-changes"
# puts back the boot-check number of /boot/firmware's line in /etc/fstab (same as in install.sh)
fstab_boot_pass() {
    F="$R/etc/fstab"
    [ -f "$F" ] || return 1
    awk -v p="$1" '$1 !~ /^#/ && $2 == "/boot/firmware" && NF == 6 && $6 ~ /^[0-9]+$/ && match($0, /[0-9]+[ \t]*$/) {
        t = substr($0, RSTART); d = t; sub(/[ \t]*$/, "", d); $0 = substr($0, 1, RSTART - 1) p substr(t, length(d) + 1) } { print }' \
        "$F" > "$F.kirabako-tmp" || return 1
    if [ -s "$F.kirabako-tmp" ] && [ "$(wc -l < "$F")" = "$(wc -l < "$F.kirabako-tmp")" ]; then cat "$F.kirabako-tmp" > "$F"; fi
    rm -f "$F.kirabako-tmp"
}
if [ -f "$REC" ]; then
    while read -r what; do
        case "$what" in
            cloud-init) rm -f "$R/etc/cloud/cloud-init.disabled" ;;
            fsck-boot=*) fstab_boot_pass "${what#fsck-boot=}" || true ;;
            swap-zram) rm -f "$R/etc/rpi/swap.conf.d/90-kirabako.conf" ;;
            swap-gen) rm -f "$R/etc/systemd/system-generators/rpi-swap-generator" "$R/etc/systemd/zram-generator.conf.d/zz-kirabako.conf" ;;
            ?*) systemctl enable "$what" > /dev/null 2>&1 || true ;;
        esac
    done < "$REC"
    rm -f "$REC"
fi
systemctl enable getty@tty1.service > /dev/null 2>&1 || true
rm -f "$R/etc/systemd/system/kirabako.service" "$R/etc/systemd/system/kirabako-card@.service" \
      "$R/etc/systemd/system/kirabako-zram.service" \
      "$R/etc/udev/rules.d/99-kirabako-card.rules" "$R/etc/sudoers.d/kirabako" "$R/etc/kirabako.conf"
for f in cmdline.txt config.txt; do
    B="$R/boot/firmware/$f.kirabako-backup"
    if [ -f "$B" ]; then mv -f "$B" "$R/boot/firmware/$f"; fi
done
rm -rf "$R/opt/kirabako"
rm -f "$R/boot/firmware/overlays/kirabako-handheld.dtbo"
if [ "$PURGE" = yes ]; then
    rm -rf "$R/var/lib/kirabako"
    # only an account install.sh made itself: never the Pi's own login, even if it is called kirabako
    if [ -e "$R/etc/kirabako-user-created" ]; then
        userdel kirabako > /dev/null 2>&1 || true
        rm -f "$R/etc/kirabako-user-created"
    fi
fi
systemctl daemon-reload > /dev/null 2>&1 || true
udevadm control --reload > /dev/null 2>&1 || true
echo "kirabako: removed. The boot partition's kirabako folder (your cartridges and the log) is left in place."
