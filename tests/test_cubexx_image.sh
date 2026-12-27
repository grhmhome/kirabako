#!/bin/sh
# Tests kbsys, the power-button, battery and card-slot program of the Kirabako-only RG CubeXX card, on this computer:
# a made-up /sys, a pipe as the button, a stand-in for the power script. (The finished card itself is tested in a
# virtual machine by platform/rg-cubexx/image/vm/test-image.py, which needs QEMU and is run by hand.)
# Usage: tests/test_cubexx_image.sh [C compiler]
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; I="$HERE/../platform/rg-cubexx/image"; CC="${1:-${CC:-cc}}"
T="$(mktemp -d)"; PID=""; PID2=""
trap '[ -n "$PID" ] && kill $PID $PID2 2>/dev/null; rm -rf "$T"' EXIT
fails=0
check() { if eval "$2"; then echo "  ok   $1"; else echo "  FAIL $1"; fails=$((fails + 1)); fi; }
wait_for() { n=0; while [ $n -lt "$2" ]; do eval "$1" && return 0; sleep 0.1; n=$((n + 1)); done; return 1; }

SH="$(command -v dash || command -v sh)"
for f in "$I/init" "$I"/root/etc/kirabako/* "$I/vm/init-vm"; do case "$f" in */version) ;; *) check "$(basename "$f"): shell syntax" "$SH -n '$f'";; esac; done
"$CC" -std=gnu11 -O1 -Wall -Wextra -Werror -I"$HERE/../engine/graphics" -o "$T/kbsys" "$I/kbsys.c" || exit 1

# ---- updates: that part of /init on a made-up card, with the power gone before each command it runs
if command -v python3 >/dev/null; then
U="$T/up"; Y="$U/card/Kirabako/System"; mkdir -p "$U/stub"
{ echo 'CARD=x; NOTICE=""; S="$U/card/Kirabako/System"'
  sed -n '/^# ---- updates/,/^export KB_CARD/p' "$I/init" | grep -v '^export KB_CARD' | sed 's#sha256sum -c -s#sha256sum -c --status#; s#/card/#"$U"/card/#g
    s#/tmp/new#"$U"/new#g; s#/etc/kirabako/version#"$U"/root/etc/kirabako/version#g; s#files/\. /$#files/. "$U"/root/#'
  echo 'echo "$NOTICE" > "$U/notice"'; } > "$U/part"
for c in mv cp rm sync mkdir cmp tar; do
    printf '#!/bin/sh\nn=$(($(cat "$U/n") + 1)); echo $n > "$U/n"\n[ $n = "$CUT" ] && { kill -9 $PPID; exit 1; }\nexec %s "$@"\n' "$(command -v $c)" > "$U/stub/$c"
done
chmod +x "$U"/stub/*
for v in 1 2; do
    mkdir -p "$U/u$v/usr/bin"; echo "$v" > "$U/u$v/usr/bin/kirabako"; python3 "$I/kbimage.py" kbu "$U/u$v" $v "$U/$v.kbu" >/dev/null
done
card() { rm -rf "$U/card"; mkdir -p "$U/card/Update" "$Y"; cp "$U/1.kbu" "$Y/current.kbu"; }   # version 1 is installed
boot() {   # CUT: the number of the command the power goes before; 0: it does not
    rm -rf "$U/root"; mkdir -p "$U/root/etc/kirabako"; echo base > "$U/root/etc/kirabako/version"; echo 0 > "$U/n"
    ( export U CUT="$1" PATH="$U/stub:$PATH"; "$SH" "$U/part" ) >/dev/null 2>&1
}
is() { cmp -s "$Y/$1.kbu" "$U/$2.kbu"; }
runs() { [ "$(cat "$U/root/etc/kirabako/version")" = "$1" ]; }
card; cp "$U/2.kbu" "$U/card/Update/"; boot 0; n="$(cat "$U/n")"
check "an update goes in" "runs 2 && is current 2 && is previous 1 && [ ! -e '$U/card/Update/2.kbu' ]"
bad=""; k=1
while [ $k -le "$n" ]; do
    card; cp "$U/2.kbu" "$U/card/Update/"; boot $k; boot 0
    runs 2 && is current 2 && is previous 1 && [ ! -e "$U/card/Update/2.kbu" ] || bad="$bad $k"
    k=$((k + 1))
done 2>/dev/null
check "and the power may go before any of its $n commands$bad" "[ -z '$bad' ] && [ $n -gt 10 ]"
card; cp "$U/2.kbu" "$U/card/Update/"; boot 0; cp "$U/2.kbu" "$U/card/Update/"; boot 0
check "the same one again: the version before is kept" "is current 2 && is previous 1"
boot 0; boot 0; boot 0
check "three starts that fail: the version before is back" "runs 1 && is current 1 && is failed 2"
bad=""
for k in 1 2 3 4; do
    card; cp "$U/2.kbu" "$Y/previous.kbu"; echo 3 > "$Y/tries"; boot $k; boot 0
    runs 2 && is current 2 || bad="$bad $k"
done 2>/dev/null
check "also when the power goes meanwhile$bad" "[ -z '$bad' ]"
card; cp "$U/2.kbu" "$Y/previous.kbu"; : > "$Y/current.kbu"; boot 0; boot 0
check "a damaged one: the version before is back" "runs 2 && is current 2"
card; head -c 200 "$U/2.kbu" > "$U/card/Update/a b (1).kbu"; boot 0
check "half a file is not installed" "runs 1 && grep -q '^a b (1).kbu was not installed: the file is damaged' '$U/notice' && [ -e '$U/card/Update/a b (1).kbu.bad' ]"
fi

R="$T/r"; P="$R/sys/class/power_supply"
mkdir -p "$R/dev/input" "$R/run" "$R/etc/kirabako" "$R/sys/block/mmcblk0" "$R/sys/class/backlight/b" "$R/sys/class/graphics/fb0" "$P/axp2202-battery" "$P/usb"
printf '#!/bin/sh\necho "$1" >> "%s/power.log"\n' "$T" > "$R/etc/kirabako/power"; chmod +x "$R/etc/kirabako/power"
echo Battery > "$P/axp2202-battery/type"; echo Discharging > "$P/axp2202-battery/status"; echo 3800000 > "$P/axp2202-battery/voltage_now"
echo USB > "$P/usb/type"; echo 0 > "$P/usb/online"
echo 100 > "$R/sys/class/backlight/b/brightness"; echo 200 > "$R/sys/class/backlight/b/max_brightness"
export KBSYS_ROOT="$R"; : > "$T/power.log"

check "brightness, read" "[ \"\$('$T/kbsys' brightness)\" = 50 ]"
"$T/kbsys" brightness 80
check "brightness, set" "[ \"\$(cat '$R/sys/class/backlight/b/brightness')\" = 160 ]"
"$T/kbsys" screen off
check "screen off" "[ \"\$(cat '$R/sys/class/backlight/b/brightness')\" = 0 ] && [ \"\$(cat '$R/sys/class/graphics/fb0/blank')\" = 4 ]"
"$T/kbsys" screen on
check "screen on, as bright as before" "[ \"\$(cat '$R/sys/class/backlight/b/brightness')\" = 160 ] && [ \"\$(cat '$R/sys/class/graphics/fb0/blank')\" = 0 ]"

# a second console, switched on by its charger and left alone: looked at again at the end
cp -r "$R" "$T/c"; echo 1 > "$T/c/sys/class/power_supply/usb/online"; mkfifo "$T/c/dev/input/event0"
KBSYS_ROOT="$T/c" "$T/kbsys" daemon 2>"$T/log2" & PID2=$!
exec 8<>"$T/c/dev/input/event0"
C="$T/c/sys/class/backlight/b/brightness"

mkfifo "$R/dev/input/event0"
KB_BOOT_DISK=mmcblk0 "$T/kbsys" daemon 2>"$T/log" & PID=$!
exec 9<>"$R/dev/input/event0"
cat > "$T/ev.c" <<'EOF'
#include <linux/input.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
int main(int c, char **v) { struct input_event e; memset(&e, 0, sizeof e); e.type = EV_KEY; e.code = (unsigned short)atoi(v[c - 2]); e.value = atoi(v[c - 1]); return write(1, &e, sizeof e) != sizeof e; }
EOF
"$CC" -o "$T/ev" "$T/ev.c"
key() { "$T/ev" "$1" "$2" >&9; }
sleep 0.5
key 304 1; key 304 0; sleep 0.3
check "other buttons do nothing" "[ ! -s '$T/power.log' ]"
key 116 1; sleep 0.2; key 116 0
check "short press: sleep" "wait_for \"grep -qx sleep '$T/power.log'\" 20"
key 116 1; key 116 0; sleep 0.5
check "a press within a second of waking is not a command" "[ \"\$(wc -l < '$T/power.log')\" -eq 1 ]"
sleep 0.8
key 116 1
check "held: off, while it is still held" "wait_for \"grep -qx off '$T/power.log'\" 30"
key 116 0; sleep 0.3
check "and only that" "[ \"\$(wc -l < '$T/power.log')\" -eq 2 ]"
mkdir "$R/sys/block/mmcblk1"
check "a second card is looked at once" "wait_for \"grep -q 'nothing readable on mmcblk1' '$T/log'\" 40"
# battery: empty by its voltage, but only when three looks in a row say so and no charger is in
: > "$T/power.log"
echo 1 > "$P/usb/online"; echo 3200000 > "$P/axp2202-battery/voltage_now"
sleep 32
check "charger in: stays on" "[ ! -s '$T/power.log' ]"
echo 0 > "$P/usb/online"
check "battery empty: switches off" "wait_for \"grep -qx off '$T/power.log'\" 400"
check "still running" "kill -0 $PID"
check "only charging: the screen goes dark after a minute" "wait_for \"[ \\\"\\\$(cat '$C')\\\" = 0 ]\" 400"
"$T/ev" 304 1 >&8
check "and a button lights it again" "wait_for \"[ \\\"\\\$(cat '$C')\\\" = 160 ]\" 30"
[ $fails -eq 0 ] || cat "$T/log" "$T/log2"
echo "$fails failures"
[ $fails -eq 0 ]
