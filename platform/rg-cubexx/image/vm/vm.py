"""Runs the finished card in QEMU's "virt" machine (another kernel, the card's own everything else): press buttons, run
commands, take pictures of the screen. See test-image.py."""
import os, re, socket, subprocess, time


class VM:
    def __init__(self, kernel, initrd, card, work, slot2=None, wav=None, append=''):
        self.w = work
        for s in ('ser', 'mon'):
            if os.path.exists(f'{work}/{s}'):
                os.unlink(f'{work}/{s}')
        a = ['qemu-system-aarch64', '-M', 'virt', '-cpu', 'cortex-a53', '-smp', '2', '-m', '1024', '-nodefaults', '-display', 'none',
             '-kernel', kernel, '-initrd', initrd, '-append', 'console=ttyAMA0 loglevel=3 rdinit=/init panic=0 ' + append,
             '-serial', f'unix:{work}/ser,server=on,wait=off', '-monitor', f'unix:{work}/mon,server=on,wait=off',
             '-device', 'bochs-display,xres=720,yres=720,romfile=',
             '-device', 'sdhci-pci,id=s0', '-drive', f'id=c0,if=none,format=raw,file={card}', '-device', 'sd-card,drive=c0',
             '-audiodev', f'wav,id=a,path={wav}' if wav else 'none,id=a',
             '-device', 'intel-hda', '-device', 'hda-output,audiodev=a']
        if slot2:
            a += ['-device', 'sdhci-pci,id=s1', '-drive', f'id=c1,if=none,format=raw,file={slot2}', '-device', 'sd-card,drive=c1']
        self.log = open(f'{work}/qemu.log', 'w')
        self.p = subprocess.Popen(a, stdout=self.log, stderr=self.log)
        self.ser, self.mon = self._c('ser'), self._c('mon')
        self.buf = b''
        self.t0 = time.time()
        self.n = 0

    def _c(self, n):
        for _ in range(100):
            try:
                s = socket.socket(socket.AF_UNIX)
                s.connect(f'{self.w}/{n}')
                s.settimeout(0.2)
                return s
            except OSError:
                time.sleep(0.1)
        raise SystemExit('QEMU did not start: ' + open(f'{self.w}/qemu.log').read())

    def _read(self):
        try:
            d = self.ser.recv(65536)
            self.buf += d
            return bool(d)
        except (socket.timeout, OSError):
            return False

    def sh(self, cmd, timeout=90):
        """run a command in the machine and return what it prints"""
        self.n += 1
        mark = f'@{self.n}@'
        self.buf = b''
        self.ser.sendall(f'{cmd}\n__r=$?; echo; echo {mark[:-1]}"@"$__r\n'.encode())
        end = time.time() + timeout
        pat = re.compile(re.escape(mark).encode() + rb'(\d+)')
        while time.time() < end:
            self._read()
            m = pat.search(self.buf)
            if m:
                self.rc = int(m[1])
                # (what a command that was given up on printed afterwards does not belong to this one)
                return re.split(rb'@\d+@\d+\s', self.buf[:m.start()])[-1].decode('utf-8', 'replace').strip()
        raise TimeoutError(f'{cmd!r}: {self.buf[-2000:]!r}')

    def wait_boot(self, timeout=90):
        """until the shell on the serial line is there (nothing may be typed before that: half a line would confuse it)"""
        end = time.time() + timeout
        while time.time() < end and b'SHELL-IS-UP' not in self.buf:
            self._read()
            if self.p.poll() is not None:
                raise SystemExit('QEMU ended: ' + open(f'{self.w}/qemu.log').read())
        time.sleep(0.5)
        if 'ready' not in self.sh('echo ready', 10):
            raise SystemExit(f'the machine did not start: {self.buf[-3000:]!r}')

    def wait(self, cond, timeout=60):
        """until the shell condition is true"""
        end = time.time() + timeout
        while time.time() < end:
            try:
                self.sh(cond, 8)
                if self.rc == 0:
                    return True
            except TimeoutError:            # the machine is just restarting
                pass
            time.sleep(0.3)
        return False

    def pad(self, *lines):
        self.sh("printf '%s\\n' " + ' '.join(f"'{x}'" for x in lines) + ' > /run/vpad')
        t = 0.6                                             # as long as vpad.c takes
        for x in lines:
            k, n = x.split()[0], int(x.split()[-1]) if x.split()[-1].isdigit() else 0
            t += {'wait': n, 'tap': max(n, 250) + 250, 'hat': 500}.get(k, 0) / 1000
        time.sleep(t)

    def shot(self, name):
        p = f'{self.w}/{name}.ppm'
        if os.path.exists(p):
            os.unlink(p)
        self.mon.sendall(f'screendump {p}\n'.encode())
        for _ in range(50):
            time.sleep(0.1)
            if os.path.exists(p) and os.path.getsize(p) > 1000:
                time.sleep(0.2)
                return p

    def ended(self, timeout=30):
        try:
            self.p.wait(timeout)
            return True
        except subprocess.TimeoutExpired:
            return False

    def kill(self):
        self.p.kill()
        self.p.wait()
