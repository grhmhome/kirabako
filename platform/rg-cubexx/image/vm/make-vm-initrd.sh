#!/usr/bin/env bash
# make-vm-initrd.sh BUILD-DIR KERNEL-PACKAGE-ROOT OUT: the card's memory file system plus drivers for QEMU's "virt" machine
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; B="$1"; K="$2"; OUT="$3"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
cp -a "$B/root/." "$T/"; mv "$T/init" "$T/init.card"; cp "$HERE/init-vm" "$T/init"; chmod 755 "$T/init"
aarch64-linux-gnu-gcc -Os -static -o "$T/bin/vpad" "$HERE/vpad.c"
mkdir -p "$T/vm"
python3 - "$K" "$T/vm" <<'PY'
import os, subprocess, sys
root, out = sys.argv[1:]
base = [os.path.join(root, 'lib/modules', v) for v in os.listdir(root + '/lib/modules')][0]
mods = {}
for dp, _, fn in os.walk(base):
    for f in fn:
        if f.endswith('.ko.zst'):
            mods[f[:-7].replace('-', '_')] = os.path.join(dp, f)
order = []
def need(m):
    m = m.replace('-', '_')
    if m not in mods or m in order:
        return
    ko = os.path.join(out, m + '.ko')
    subprocess.run(['zstd', '-dqf', mods[m], '-o', ko], check=True)
    d = open(ko, 'rb').read()
    i = d.find(b'\0depends=')
    dep = d[i + 9:d.index(b'\0', i + 9)].decode()
    for x in filter(None, dep.split(',')):
        need(x)
    if m not in order:
        order.append(m)
for m in ['nls_iso8859_1', 'nls_utf8', 'exfat', 'bochs', 'sdhci_pci', 'mmc_block', 'snd_hda_codec_generic', 'snd_hda_intel', 'test_power', 'rtc_pl031']:
    need(m)
open(os.path.join(out, 'order'), 'w').write(''.join(m + '.ko\n' for m in order))
print('drivers:', ' '.join(order))
PY
python3 "$HERE/../kbimage.py" cpio "$T" "$OUT"
