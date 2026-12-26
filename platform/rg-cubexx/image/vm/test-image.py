#!/usr/bin/env python3
"""Tests a finished Kirabako card in a virtual machine: test-image.py BUILD-DIR KERNEL INITRD WORK-DIR EXTRA.kbx

BUILD-DIR is build-image.sh's KB_KEEP folder. The machine is QEMU's "virt" board with Ubuntu's arm64 kernel, because no
emulator has the RG CubeXX's own chip: this proves everything on the card except the boot loader, KNULLI's kernel and
its drivers. The card, the memory file system, Kirabako and every script are the real ones."""
import array, os, shutil, struct, subprocess, sys, time, wave
from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from vm import VM

B, KERNEL, INITRD, W, EXTRA = sys.argv[1:6]
ONLY = sys.argv[6:]
KBI = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'kbimage.py')
CARD, FAT = f'{W}/card.img', f'{W}/card.img@@{147456 * 512}'
os.makedirs(W, exist_ok=True)
env = dict(os.environ, MTOOLS_SKIP_CHECK='1')
fails = 0


def ok(what, good, more=''):
    global fails
    fails += not good
    print(('  ok   ' if good else '  FAIL ') + what + ('' if good else f'   {more}'), flush=True)


def m(*a, check=True):
    r = subprocess.run(a, env=env, capture_output=True, text=True, errors='replace')
    if check and r.returncode:
        raise SystemExit(f'{a}: {r.stderr}')
    return r.stdout


def put(src, dst):
    m('mcopy', '-o', '-i', FAT, src, f'::{dst}')


def get(name):
    return m('mtype', '-i', FAT, f'::{name}', check=False)


def listing(d='/'):
    return m('mdir', '-b', '-i', FAT, f'::{d}', check=False)


def fsck():
    """the drive on the card, checked without changing it"""
    p = f'{W}/fat.chk'
    with open(CARD, 'rb') as f, open(p, 'wb') as g:
        f.seek(147456 * 512)
        for _ in range(1024):
            g.write(f.read(1 << 20))
    r = subprocess.run(['fsck.fat', '-n', p], capture_output=True, text=True)
    os.unlink(p)
    return r.returncode == 0 and 'Dirty' not in r.stdout, r.stdout


def fresh():
    shutil.copyfile(f'{B}/kirabako-rg-cubexx.img', CARD)
    subprocess.run(['truncate', '-s', '2G', CARD], check=True)   # a bigger card than the image, as in real life


def start(**k):
    v = VM(KERNEL, INITRD, CARD, W, **k)
    v.wait_boot()
    return v


def running(v):
    return v.wait("grep -q 'first picture' /run/kirabako.log && pidof kirabako", 60)


def off(v, how='tap 116 2300'):
    v.sh(f"echo '{how}' > /run/vpad &")
    return v.ended(40)


def img(v, name):
    p = v.shot(name)
    i = Image.open(p).convert('RGB')
    i.save(p[:-4] + '.png')
    return i


def kbu(name, version, change=None):
    t = f'{W}/kbu'
    shutil.rmtree(t, ignore_errors=True)
    shutil.copytree(f'{B}/update', t)
    if change:
        change(t)
    subprocess.run([sys.executable, KBI, 'kbu', t, version, f'{W}/{name}'], check=True, stdout=subprocess.DEVNULL)
    return f'{W}/{name}'


def sect(n):
    if ONLY and n not in ONLY:
        return False
    print(n, flush=True)
    return True


if sect('first'):
    fresh()
    v = start(wav=f'{W}/sound.wav')
    ok('starts straight into Kirabako', running(v), v.sh('cat /run/boot.log /run/kirabako.log'))
    log = v.sh('cat /run/kirabako.log')
    ok('19 programs: 12 built in, 7 on the card', '19 programs' in log, log)
    ok('the pad has the console\'s own button map', 'anbernic-h700 map' in log, log)
    ok('sound device open', 'audio: ALSA "default"' in log, log)
    ok('the screen settings tool finds the sound chip', 'Invalid' not in v.sh('cat /run/sound.log'), v.sh('cat /run/sound.log'))
    ok('nothing else runs', v.sh("ps | grep -v '\\[' | grep -c -i -E 'emulationstation|dbus|pipewire|udev|NetworkManager|sshd'") == '1' or v.rc == 1, v.sh('ps'))
    home = img(v, 'home')
    ok('every pixel is one of five colours', len(set(home.get_flattened_data())) <= 5)
    v.pad('hat 17 1')
    b = img(v, 'down')
    ok('D-pad moves the choice', b.crop((0, 60, 720, 680)).tobytes() != home.crop((0, 60, 720, 680)).tobytes())
    v.pad('hat 17 -1', 'tap 306 100', 'wait 300')
    img(v, 'library')
    v.pad('tap 306 100', 'wait 500', 'tap 306 100', 'wait 2500')
    log = v.sh('cat /run/kirabako.log')
    ok('A opens the Library and starts a program', 'launched' in log or 'cartridge' in log, log[-600:])
    img(v, 'program')
    v.pad('tap 312 1500', 'wait 300')
    ok('MENU held goes back to the menu', 'returned to OS' in v.sh('cat /run/kirabako.log'))
    v.pad('tap 114 80', 'wait 300', 'tap 114 80', 'wait 100')
    img(v, 'volume')
    v.wait('grep -q "master = 6" /card/Kirabako/settings.cfg', 10)
    ok('volume keys, remembered on the card', 'master = 6' in v.sh('cat /card/Kirabako/settings.cfg'), v.sh('cat /card/Kirabako/settings.cfg'))
    v.pad('key 312 down', 'tap 115 80', 'key 312 up', 'wait 100')
    img(v, 'brightness')
    ok('MENU + volume = brightness', 'kbsys brightness' in v.sh('cat /run/kirabako.log'))
    # the clock
    v.sh('/etc/kirabako/setclock "2027-03-04 17:06"')
    ok('the clock can be set', v.sh('date "+%F %H:%M"') == '2027-03-04 17:06', v.sh('date'))
    ok('and the clock chip with it', '17:06' in v.sh('hwclock -u -r') or '17:07' in v.sh('hwclock -u -r'), v.sh('hwclock -u -r'))
    time.sleep(3)
    img(v, 'clock')
    # sleep: a short press; the machine's clock chip wakes it
    v.sh('echo 0 > /sys/class/rtc/rtc0/wakealarm; echo +9 > /sys/class/rtc/rtc0/wakealarm')
    v.sh("(echo 'tap 116 150' > /run/vpad) &")
    time.sleep(16)
    try:
        t = v.sh('cat /run/kbsys.log; dmesg | grep -i suspend | tail -n 4', 30)
    except TimeoutError:
        t = 'the machine did not wake up'
    ok('short press on the power button: sleeps, and wakes up', 'power: sleep' in t and 'did not go to sleep' not in t and 'suspend exit' in t, t)
    ok('Kirabako runs on after that', v.wait('pidof kirabako', 5) and t.count('power: sleep') == 1, t)
    ok('the log is on the card', v.wait('grep -q "== battery" /card/kirabako-log.txt', 40), v.sh('ls -la /card'))
    ok('held power button: switches off', off(v))
    v.kill()
    c, t = fsck()
    ok('the card was closed properly', c, t)
    ok('last-session.txt', 'power: off' in get('Kirabako/last-session.txt'))
    open(f'{W}/kirabako-log.txt', 'w').write(get('kirabako-log.txt'))
    with wave.open(f'{W}/sound.wav') as f:
        pcm = array.array('h', f.readframes(f.getnframes()))
    ok('there was sound', max(map(abs, pcm), default=0) > 500, max(map(abs, pcm), default=0))

if sect('games'):
    put(EXTRA, 'Games/')
    v = start()
    running(v)
    ok('a .kbx dropped into Games is in the Library', '20 programs' in v.sh('cat /run/kirabako.log'), v.sh('cat /run/kirabako.log'))
    ok('settings kept', 'master = 6' in v.sh('cat /card/Kirabako/settings.cfg'))
    ok('off', off(v))
    v.kill()

OLD = os.environ.get('OLD_IMAGE')      # a card made earlier (.img.gz) and today's update file, as people have them
if OLD and sect('upgrade'):
    with open(CARD, 'wb') as g:
        subprocess.run(['gzip', '-dc', OLD], stdout=g, check=True)
    subprocess.run(['truncate', '-s', '2G', CARD], check=True)
    v = start(); running(v); old = v.sh('cat /etc/kirabako/version'); off(v); v.kill()
    put(os.environ['UPDATE'], 'Update/')
    open(f'{W}/palettes.txt', 'w').write('My Palette 1|#ffffff #102030 #804020 #c08040 #406080\n')
    put(f'{W}/palettes.txt', 'Kirabako/')
    v = start()
    ok('starts', running(v), v.sh('cat /run/boot.log'))
    new = v.sh('cat /etc/kirabako/version')
    ok(f'{old} became {new}', new != old and 'was updated to version' in v.sh('cat /run/boot.log'), v.sh('cat /run/boot.log'))
    ok('there is a Palettes folder', v.sh('ls -d /card/Palettes') == '/card/Palettes')
    v.sh("printf 'ffe0a0\\n201010\\n803030\\nc06040\\n401818\\n' > /card/Palettes/night-train.hex")
    v.pad('wait 400', 'tap 306 100', 'wait 400')        # Y is A: the notice goes away
    # Settings > Theme: the two palettes stand before the built-in themes
    v.pad(*['hat 17 1', 'hat 17 1', 'tap 306 100', 'wait 300', 'hat 17 1', 'hat 17 1', 'tap 306 100', 'wait 300', 'hat 17 -1'])
    img(v, 'own-theme')
    v.pad('tap 306 100', 'wait 300', 'tap 305 100', 'wait 300')
    ok('a palette from the card is the system theme', 'Night train' in v.sh('cat /card/Kirabako/settings.cfg'), v.sh('cat /card/Kirabako/settings.cfg'))
    img(v, 'own-theme-home')
    v.pad('hat 17 -1', 'hat 17 -1', 'tap 306 100', 'wait 400', 'tap 306 100', 'wait 400', 'tap 306 100', 'wait 9000', 'tap 312 1500', 'wait 400')
    log = v.sh('cat /run/kirabako.log')
    ok('the speed of a game is in the log', 'pictures/s' in log, log[-500:])
    print('       ' + ' | '.join(l[16:] for l in log.splitlines() if 'speed:' in l or 'screen:' in l))
    ok('off', off(v))
    ok('and on the card', 'pictures/s' in get('Kirabako/last-session.txt'))
    v.kill()
    # five greys that are nearly the same are a theme like any other; C gives it another name, in the file, too
    v = start(); running(v)
    ok('the README on the card is the new one', 'settings.cfg' in v.sh('cat /card/README.txt'))
    v.sh("printf '909090\\n919191\\n929292\\n939393\\n949494\\n' > /card/Palettes/a-fog.hex; rm /card/Kirabako/settings.cfg")
    off(v); v.kill(); m('mdel', '-i', FAT, '::/Kirabako/settings.cfg')
    v = start(); running(v)
    down, up, a, b, c = 'hat 17 1', 'hat 17 -1', 'tap 306 100', 'tap 305 100', 'tap 304 100'
    v.pad(down, down, a, 'wait 300', down, down, a, 'wait 300', up, up, c, 'wait 300', *[b] * 5, a, 'wait 100', 'tap 311 100', 'wait 500')
    img(v, 'renamed')
    names = v.sh('ls /card/Palettes')
    ok('renamed on the card', 'A.hex' in names and 'a-fog' not in names, names)
    v.pad(a, 'wait 300', b, 'wait 300')
    ok('greys are taken as the theme', '949494 A' in v.sh('cat /card/Kirabako/settings.cfg'), v.sh('cat /card/Kirabako/settings.cfg'))
    img(v, 'greys')
    off(v); v.kill()
    v = start(); running(v); ok('still at the next start', 'theme A' in v.sh('cat /run/kirabako.log')); off(v); v.kill()
    m('mdel', '-i', FAT, '::/Kirabako/settings.cfg')      # what one does on a computer
    v = start(); running(v)
    ok('settings.cfg deleted: the standard look is back', 'theme Kawaii' in v.sh('cat /run/kirabako.log'), v.sh('cat /run/kirabako.log'))
    ok('the palette is still on the card', 'A.hex' in v.sh('ls /card/Palettes'))
    img(v, 'reset')
    off(v); v.kill()

if sect('update'):
    put(kbu('kirabako-update-test-2.kbu', 'test-2'), 'Update/')
    v = start()
    ok('starts', running(v), v.sh('cat /run/boot.log'))
    t = v.sh('cat /run/boot.log')
    ok('the update went in', 'updated to version test-2' in t and 'running update test-2' in t, t)
    ok('and runs', v.sh('cat /etc/kirabako/version') == 'test-2')
    img(v, 'updated')
    ok('the dropped file is gone', 'kbu' not in v.sh('ls /card/Update'))
    ok('after ten seconds the version counts as good', v.wait('[ ! -e /card/Kirabako/System/tries ]', 30))
    off(v); v.kill()
    v = start(); running(v)
    ok('still there at the next start, without the message', v.sh('cat /etc/kirabako/version') == 'test-2' and 'updated' not in v.sh('cat /run/boot.log'))
    ok('games and settings kept', '20 programs' in v.sh('cat /run/kirabako.log') and 'master = 6' in v.sh('cat /card/Kirabako/settings.cfg'))
    off(v); v.kill()

if sect('bad updates'):
    p = kbu('cut.kbu', 'test-3')
    d = open(p, 'rb').read()
    open(p, 'wb').write(d[:len(d) * 2 // 3])
    put(p, '/')
    v = start(); running(v)
    ok('a file that was not copied completely is refused', 'cut.kbu was not installed: the file is damaged' in v.sh('cat /run/boot.log') and v.sh('cat /etc/kirabako/version') == 'test-2', v.sh('cat /run/boot.log'))
    img(v, 'refused')
    off(v); v.kill()
    ok('and set aside', 'cut.kbu.bad' in listing())
    p = kbu('pi.kbu', 'test-4')
    import gzip, io, tarfile
    raw = gzip.open(p).read().replace(b'device=rg-cubexx', b'device=raspberry')
    open(p, 'wb').write(gzip.compress(raw))
    put(p, 'Update/')
    v = start(); running(v)
    ok('one for another console is refused', 'not for this console' in v.sh('cat /run/boot.log') and v.sh('cat /etc/kirabako/version') == 'test-2', v.sh('cat /run/boot.log'))
    off(v); v.kill()

    def crash(t):
        open(t + '/usr/bin/kirabako', 'w').write('#!/bin/sh\necho broken\nexit 1\n')
        os.chmod(t + '/usr/bin/kirabako', 0o755)
    put(kbu('crash.kbu', 'test-5', crash), 'Update/')
    v = start()
    # it fails three times, the console restarts by itself (QEMU carries on) and the version before it is back
    v.buf = b''
    v.wait_boot()       # nothing is typed while it restarts
    good = v.wait("[ \"$(cat /etc/kirabako/version)\" = test-2 ] && pidof kirabako", 90)
    ok('an update that crashes is taken out again by itself', good and 'The version before it is back' in v.sh('cat /run/boot.log'), v.sh('cat /run/boot.log'))
    off(v); v.kill()

    def hang(t):
        open(t + '/usr/bin/kirabako', 'w').write('#!/bin/sh\nexec sleep 100000\n')
        os.chmod(t + '/usr/bin/kirabako', 0o755)
    put(kbu('hang.kbu', 'test-6', hang), 'Update/')
    seen = []
    for i in range(4):
        v = start()
        v.wait('[ -s /run/kirabako.log ]', 20)
        seen.append(v.sh('cat /etc/kirabako/version'))
        time.sleep(2)
        v.kill()                                    # the battery is pulled
    ok('one that hangs is out after three starts', seen == ['test-6'] * 3 + ['test-2'], seen)

if sect('power cut'):
    v = start(); running(v)
    v.sh('for i in 1 2 3 4 5; do dd if=/dev/urandom of=/card/junk$i bs=64k count=20; done >/dev/null 2>&1')
    v.kill()
    v = start()
    ok('starts after a power cut', running(v), v.sh('cat /run/boot.log'))
    ok('and repairs the card first', 'checking' in v.sh('cat /run/boot.log'), v.sh('cat /run/boot.log'))
    ok('writable', v.sh('echo hello > /card/hello && cat /card/hello') == 'hello')
    ok('settings survive', 'master = 6' in v.sh('cat /card/Kirabako/settings.cfg'))
    off(v); v.kill()
    c, t = fsck()
    ok('the card is clean', c, t)

if sect('second card'):
    s = f'{W}/slot2.img'
    with open(s, 'wb') as f:
        f.truncate(64 << 20)
    subprocess.run(['mkfs.vfat', '-n', 'GAMES', s], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(['mcopy', '-i', s, EXTRA, '::/'], check=True, env=env)
    v = start(slot2=s); running(v)
    ok('the card in the right slot is opened', v.wait('ls /media/*/*.kbx', 15), v.sh('cat /run/kbsys.log; ls /dev/mmc*'))
    time.sleep(4)
    img(v, 'slot')
    ok('and cannot be damaged (read-only)', 'ro' in v.sh('grep /media/ /proc/mounts').split()[3].split(','))
    off(v); v.kill()

if sect('no Kirabako'):
    # neither an update nor the built-in program at fault to swap: the message screen
    v = start(); running(v)
    v.sh('rm -f /card/Kirabako/System/*.kbu; cp /bin/busybox /tmp/x; printf "#!/bin/sh\\nexit 1\\n" > /tmp/k; chmod +x /tmp/k; mv /tmp/k /usr/bin/kirabako; killall -KILL kirabako')
    time.sleep(8)
    i = img(v, 'message')
    ok('a message instead of a black screen', len(set(i.get_flattened_data())) == 2)
    ok('the power button still works', off(v))
    v.kill()

print(f'{fails} failures')
sys.exit(fails > 0)
