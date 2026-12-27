#!/bin/sh
# Tests the RG CubeXX launcher (platform/rg-cubexx/overlay/etc/init.d/S31emulationstation) on the host with
# dash (KNULLI's /bin/sh) and stand-ins for kirabako, EmulationStation and KNULLI's settings tool:
#   normal start/stop · device environment · "Open KNULLI" hand-over · crash fallback · use-knulli · ES disabled
# Usage: tests/test_cubexx_launcher.sh [C compiler]
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"
LAUNCHER="$HERE/../platform/rg-cubexx/overlay/etc/init.d/S31emulationstation"
CC="${1:-${CC:-cc}}"
SH="$(command -v dash || command -v sh)"
T="$(mktemp -d)"
trap 'pkill -f "$T/" 2>/dev/null; rm -rf "$T"' EXIT
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

mkdir -p "$T/bin" "$T/run" "$T/data" "$T/logs"
# a real executable called "kirabako" (pidof/killall match on the program name, as on the device)
cat > "$T/stub.c" <<'EOF'
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static volatile sig_atomic_t quit;
static void on(int s) { (void)s; quit = 1; }
int main(void) {
    const char *mode = getenv("STUB_MODE"), *out = getenv("STUB_OUT");
    FILE *f = out ? fopen(out, "a") : NULL;
    if (f) {
        fprintf(f, "run model=%s sleep=%s off=%s bright=%s frontend=%s config=%s\n", getenv("KIRABAKO_DEVICE_MODEL"),
                getenv("KIRABAKO_CMD_SLEEP"), getenv("KIRABAKO_CMD_POWEROFF"), getenv("KIRABAKO_CMD_BRIGHTNESS"),
                getenv("KIRABAKO_FRONTEND_NAME"), getenv("KIRABAKO_CONFIG_DIR"));
        fclose(f);
    }
    if (mode && !strcmp(mode, "crash")) return 1;
    if (mode && !strcmp(mode, "game")) { fprintf(stderr, "kirabako: [info] starting native cartridge x.y\n"); abort(); }
    if (mode && !strcmp(mode, "frontend")) {
        const char *flag = getenv("KIRABAKO_FRONTEND_FLAG");
        FILE *g = flag ? fopen(flag, "w") : NULL;
        if (g) fclose(g);
        return 0;
    }
    signal(SIGTERM, on);
    while (!quit) usleep(20000);
    return 0;
}
EOF
"$CC" -o "$T/bin/kirabako" "$T/stub.c" || { echo "cannot build the stub"; exit 1; }
cat > "$T/bin/emulationstation-standalone" <<EOF
#!/bin/sh
[ "\${1:-}" = "--stop-rebooting" ] && exit 0
echo es >> "$T/es.log"
EOF
cat > "$T/bin/knulli-settings-get" <<EOF
#!/bin/sh
cat "$T/es-atstartup" 2>/dev/null
EOF
chmod +x "$T/bin/"*
echo rg-cubexx > "$T/board"

mkdir -p "$T/boot"
export PATH="$T/bin:$PATH" KB_BIN="$T/bin/kirabako" KB_DIR="$T/data" KB_LOG="$T/logs/kirabako.log" KB_RUN="$T/run" \
       KB_BOARD_FILE="$T/board" KB_BOOT="$T/boot" STUB_OUT="$T/stub.log"
L() { "$SH" "$LAUNCHER" "$@"; }
wait_for() { i=0; while [ $i -lt 100 ]; do eval "$1" && return 0; sleep 0.05; i=$((i + 1)); done; return 1; }
reset() { L stop >/dev/null 2>&1; rm -rf "$T/run/"* "$T/es.log" "$T/stub.log" "$T/logs/"* "$T/data/use-knulli" "$T/es-atstartup"; }

echo "normal start / stop"
reset; export STUB_MODE=run
L start
check "kirabako is running" "wait_for 'pidof kirabako >/dev/null'"
check "device environment" "grep -q 'model=Anbernic RG CubeXX sleep=knulli-suspend off=knulli-shutdown -s bright=knulli-brightness %d frontend=KNULLI config=$T/data' '$T/stub.log'"
L stop
check "stop ends kirabako" "wait_for '! pidof kirabako >/dev/null'"
check "and the launcher loop" "wait_for '[ ! -e \"$T/run/kirabako-launcher.pid\" ]'"
sleep 0.3
check "EmulationStation not started" "[ ! -e '$T/es.log' ]"
check "kirabako ran once" "[ \"\$(grep -c '^run' '$T/stub.log')\" = 1 ]"

echo "Open KNULLI hand-over"
reset; export STUB_MODE=frontend
L start
check "EmulationStation started" "wait_for '[ -e \"$T/es.log\" ]'"
check "flag kept until restart" "[ -e '$T/run/kirabako-frontend' ]"
rm -f "$T/es.log"; L start
check "a second start goes to ES again" "wait_for '[ -e \"$T/es.log\" ]'"
check "without running kirabako" "[ \"\$(grep -c '^run' '$T/stub.log')\" = 1 ]"

echo "crash fallback"
reset; export STUB_MODE=crash
L start
check "ES after three quick failures" "wait_for '[ -e \"$T/es.log\" ]' || (sleep 3; [ -e '$T/es.log' ])"
check "kirabako tried 3 times" "[ \"\$(grep -c '^run' '$T/stub.log')\" = 3 ]"
check "logged" "grep -q 'failed to start 3 times' '$T/logs/kirabako.log'"
check "log copied to the KNULLI drive" "grep -q 'failed to start 3 times' '$T/boot/kirabako-log.txt'"

echo "a C game that crashes"
reset; export STUB_MODE=game
L start
check "Kirabako comes back every time" "wait_for '[ \"\$(cat $T/stub.log 2>/dev/null | grep -c ^run)\" -ge 5 ]' || wait_for '[ \"\$(cat $T/stub.log 2>/dev/null | grep -c ^run)\" -ge 5 ]'"
check "and is not given up" "[ ! -e '$T/es.log' ]"

echo "permanent KNULLI choice / ES disabled"
reset; export STUB_MODE=run
touch "$T/data/use-knulli"; L start
check "use-knulli starts ES" "wait_for '[ -e \"$T/es.log\" ]'"
check "not kirabako" "[ ! -e '$T/stub.log' ]"
reset; echo 0 > "$T/es-atstartup"; L start; sleep 0.3
check "system.es.atstartup=0 starts nothing" "[ ! -e '$T/es.log' ] && [ ! -e '$T/stub.log' ]"
reset

if [ "$fails" = 0 ]; then echo "test_cubexx_launcher: all passed"; else echo "test_cubexx_launcher: $fails failed"; exit 1; fi
