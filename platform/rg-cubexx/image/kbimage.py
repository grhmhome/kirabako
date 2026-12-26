#!/usr/bin/env python3
"""The byte-level work of building the Kirabako card for the RG CubeXX. Used by build-image.sh.

  kbimage.py base IMAGE.img[.gz] OUT.tar.xz SQUASHFS-ROOT   take the parts that Kirabako keeps out of a KNULLI image
  kbimage.py cpio ROOT OUT.cpio.gz                          pack the memory file system (owner root, fixed times)
  kbimage.py boot BASE-BOOT.img RAMDISK OUT.img             the same kernel with another memory file system
  kbimage.py logo OUT.bmp                                   the start picture
  kbimage.py disk BASE-DIR BOOT.img FAT.img OUT.img         put the card together
  kbimage.py check DISK.img                                 read a finished card back and check it
  kbimage.py kbu ROOT-FILES-DIR VERSION OUT.kbu             make an update file
"""
import gzip, hashlib, io, os, re, stat, struct, sys, tarfile, uuid, zlib

SEC = 512
P_BOOT = (73728, 114687)        # Linux kernel and memory file system, "boot"
P_ENV = (114688, 147455)        # the boot loader's settings, "env"
P_CARD = 147456                 # the drive a computer shows, "boot-resource"
BOOT0 = 512                     # the first boot loader starts at sector 512, the second at 32800
EPOCH = 1766534400
HERE = os.path.dirname(os.path.abspath(__file__))


def read(p):
    with open(p, 'rb') as f:
        return f.read()


def write(p, b):
    with open(p, 'wb') as f:
        f.write(b)


def die(m):
    sys.exit('kbimage: ' + m)


# ---------------------------------------------------------------- what is kept of KNULLI
KEEP = {'lib/ld-linux-aarch64.so.1': 'lib', 'lib/libc.so.6': 'lib', 'lib/libm.so.6': 'lib',
        'usr/lib/libasound.so.2': 'lib', 'usr/bin/amixer': 'bin', 'sbin/fsck.fat': 'bin'}


def tar_add(t, name, data, mode=0o644):
    i = tarfile.TarInfo(name)
    i.size, i.mode, i.mtime = len(data), mode, EPOCH
    t.addfile(i, io.BytesIO(data))


def base(img, out, root):
    f = gzip.open(img) if img.endswith('.gz') else open(img, 'rb')
    head = f.read(P_CARD * SEC)
    names = [n for n, _, _, _ in entries(head)]
    if names[:3] != ['boot', 'env', 'boot-resource']:
        die('not the KNULLI image this was written for (partitions: %s)' % names)
    with tarfile.open(out, 'w:xz', preset=9) as t:
        tar_add(t, 'base/loader.bin', head[BOOT0 * SEC:P_BOOT[0] * SEC].rstrip(b'\0'))
        tar_add(t, 'base/env.img', head[P_ENV[0] * SEC:(P_ENV[1] + 1) * SEC])
        tar_add(t, 'base/table.bin', head[:SEC * (160 + 32)])
        boot = head[P_BOOT[0] * SEC:(P_BOOT[1] + 1) * SEC]
        tar_add(t, 'base/boot.img', boot)
        for p, d in KEEP.items():
            tar_add(t, 'base/%s/%s' % (d, os.path.basename(p)), read(os.path.realpath(os.path.join(root, p))), 0o755)
    print('kept %d bytes of KNULLI' % os.path.getsize(out))


# ---------------------------------------------------------------- memory file system
def cpio(root, out):
    buf = io.BytesIO()
    ino = [0]

    def rec(name, mode, data=b'', rdev=(0, 0)):
        ino[0] += 1
        n = name.encode() + b'\0'
        h = b'070701' + b''.join(b'%08X' % v for v in (ino[0], mode, 0, 0, 1, EPOCH, len(data), 0, 0, rdev[0], rdev[1], len(n), 0))
        buf.write(h + n)
        buf.write(b'\0' * (-buf.tell() % 4))
        buf.write(data)
        buf.write(b'\0' * (-buf.tell() % 4))

    for d in ('dev', 'proc', 'sys', 'run', 'tmp', 'card', 'media', 'root'):
        os.makedirs(os.path.join(root, d), exist_ok=True)
    for dp, dn, fn in os.walk(root):
        dn.sort()
        rel = os.path.relpath(dp, root)
        if rel != '.':
            rec(rel, stat.S_IFDIR | 0o755)
        for n in sorted(fn + [x for x in dn if os.path.islink(os.path.join(dp, x))]):
            p = os.path.join(dp, n)
            r = os.path.normpath(os.path.join(rel, n))
            if os.path.islink(p):
                rec(r, stat.S_IFLNK | 0o777, os.readlink(p).encode())
            else:
                rec(r, stat.S_IFREG | (0o755 if os.stat(p).st_mode & 0o100 else 0o644), read(p))
    # the kernel opens these before the first program can mount /dev
    rec('dev/console', stat.S_IFCHR | 0o600, rdev=(5, 1))
    rec('dev/null', stat.S_IFCHR | 0o666, rdev=(1, 3))
    rec('TRAILER!!!', 0)
    raw = buf.getvalue()
    raw += b'\0' * (-len(raw) % 512)
    c = zlib.compressobj(9, zlib.DEFLATED, 31)
    write(out, c.compress(raw) + c.flush())
    print('memory file system: %d bytes, %d packed' % (len(raw), os.path.getsize(out)))


# ---------------------------------------------------------------- Android boot image (header version 0)
def boot_parts(b):
    if b[:8] != b'ANDROID!':
        die('no Android boot image')
    ksz, _, rsz, _, ssz, _, _, page = struct.unpack('<8I', b[8:40])
    up = lambda n: (n + page - 1) // page * page
    k = page
    r = k + up(ksz)
    return page, b[k:k + ksz], b[r:r + rsz], ssz, r + up(rsz)


def boot(src, ramdisk, out):
    b = read(src)
    page, kernel, _, second, _ = boot_parts(b)
    if second:
        die('unexpected second stage in the boot image')
    rd = read(ramdisk)
    h = bytearray(b[:page])
    struct.pack_into('<I', h, 16, len(rd))
    sha = hashlib.sha1()
    for part in (kernel, rd, b''):
        sha.update(part)
        sha.update(struct.pack('<I', len(part)))
    h[576:608] = sha.digest() + b'\0' * 12
    pad = lambda d: d + b'\0' * (-len(d) % page)
    o = bytes(h) + pad(kernel) + pad(rd)
    room = (P_BOOT[1] - P_BOOT[0] + 1) * SEC
    if len(o) > room:
        die('kernel and memory file system are %d bytes too big' % (len(o) - room))
    write(out, o)
    print('boot image: %d of %d bytes' % (len(o), room))


# ---------------------------------------------------------------- start picture
def logo(out):
    src = read(os.path.join(HERE, '../../../engine/graphics/kb_font_data.h')).decode()
    rows = [[int(x, 16) for x in m.split(',')] for m in re.findall(r'\{ ((?:0x[0-9a-f]{2}, ){7}0x[0-9a-f]{2}) \}', src)]
    glyph = lambda c: rows[ord(c) - 32]
    W = 240
    ink, dark, mid, light, paper = (0x4A, 0x0F, 0x28), (0xC8, 0x1F, 0x3C), (0xF2, 0x61, 0x9C), (0xFF, 0xB6, 0xD2), (0xFF, 0xF6, 0xFA)
    px = [[paper] * W for _ in range(W)]
    for y in range(6, W, 12):
        for x in range(6 + (y // 12 % 2) * 6, W, 12):
            px[y][x] = light

    def text(s, y, k, c, shade=None):
        x0 = (W - (len(s) * 6 - 1) * k) // 2
        for off, col in (((k + 1) // 2, shade), (0, c)):
            if col is None:
                continue
            for n, ch in enumerate(s):
                for j in range(8):
                    for i in range(5):
                        if glyph(ch)[j] >> (4 - i) & 1:
                            for v in range(k):
                                for u in range(k):
                                    px[y + j * k + v + off][x0 + (n * 6 + i) * k + u + off] = col
    heart = ['.oo...oo.', 'ohho.ohho', 'ohhhohhho', 'ohhhhhhho', '.ohhhhho.', '..ohhho..', '...oho...', '....o....']
    k = 6
    for j, r in enumerate(heart):
        for i, ch in enumerate(r):
            if ch != '.':
                c = ink if ch == 'o' else light if (i, j) in ((1, 1), (1, 2), (2, 1)) else mid
                for v in range(k):
                    for u in range(k):
                        px[58 + j * k + v][93 + i * k + u] = c
    text('KIRABAKO', 124, 4, dark, light)
    text('STARTING', 172, 1, dark)
    body = bytearray()
    for y in range(719, -1, -1):
        for x in range(720):
            r, g, b = px[y // 3][x // 3]
            body += bytes((b, g, r, 255))
    dib = struct.pack('<IiiHHIIiiII', 124, 720, 720, 1, 32, 3, len(body), 2835, 2835, 0, 0)
    dib += struct.pack('<4I', 0xFF0000, 0xFF00, 0xFF, 0xFF000000) + b'BGRs' + b'\0' * 48 + struct.pack('<4I', 4, 0, 0, 0)
    if len(dib) != 124:
        die('BMP header')
    write(out, struct.pack('<2sIHHI', b'BM', 138 + len(body), 0, 0, 138) + dib + body)


# ---------------------------------------------------------------- the card
def entries(d, lba=None):
    h = d[SEC:SEC + 92]
    if h[:8] != b'EFI PART':
        die('no GPT')
    elba, n, sz = struct.unpack('<QII', h[72:88])
    if lba is not None:
        elba = lba
    for i in range(n):
        e = d[elba * SEC + i * sz:][:sz]
        if len(e) == sz and any(e[:16]):
            a, b = struct.unpack('<QQ', e[32:48])
            yield e[56:128].decode('utf-16le').rstrip('\0'), a, b, bytes(e)


def disk(base_dir, boot_img, fat_img, out):
    table = read(base_dir + '/table.bin')
    loader, env, bootb = read(base_dir + '/loader.bin'), read(base_dir + '/env.img'), read(boot_img)
    fat = os.path.getsize(fat_img)
    if fat % SEC:
        die('the FAT image is not a whole number of sectors')
    last = P_CARD + fat // SEC - 1
    total = (last + 1 + 33 + 2047) // 2048 * 2048
    old = list(entries(table))
    arr = bytearray(128 * 128)
    for i, (_, a, b, e) in enumerate(old[:3]):
        e = bytearray(e)
        if i == 2:
            struct.pack_into('<QQ', e, 32, a, last)
        # (own identifiers, so that a computer never mixes this card up with a KNULLI one)
        e[16:32] = uuid.uuid5(uuid.NAMESPACE_URL, 'kirabako:rg-cubexx:%d' % i).bytes_le
        arr[i * 128:i * 128 + 128] = e
    disk_id = uuid.uuid5(uuid.NAMESPACE_URL, 'kirabako:rg-cubexx').bytes_le

    def header(mine, other, elba):
        h = bytearray(struct.pack('<8sIIIIQQQQ16sQIII', b'EFI PART', 0x10000, 92, 0, 0, mine, other, P_BOOT[0], total - 34,
                                  disk_id, elba, 128, 128, zlib.crc32(arr)))
        struct.pack_into('<I', h, 16, zlib.crc32(bytes(h)))
        return bytes(h) + b'\0' * (SEC - 92)
    mbr = bytearray(SEC)
    mbr[446:462] = struct.pack('<B3sB3sII', 0, b'\0\2\0', 0xEE, b'\xff\xff\xff', 1, total - 1)
    mbr[510:512] = b'\x55\xaa'
    with open(out, 'wb') as f:
        def at(s, b):
            f.seek(s * SEC)
            f.write(b)
        at(0, bytes(mbr))
        at(1, header(1, total - 1, 160))            # the table itself at sector 160, where this boot loader expects it
        at(160, bytes(arr))
        at(BOOT0, loader)
        at(P_BOOT[0], bootb)
        at(P_ENV[0], env)
        with open(fat_img, 'rb') as g:
            f.seek(P_CARD * SEC)
            while True:
                b = g.read(1 << 20)
                if not b:
                    break
                if any(b):
                    f.write(b)
                else:
                    f.seek(len(b), 1)
        at(total - 33, bytes(arr))
        at(total - 1, header(total - 1, 1, total - 33))
        f.truncate(total * SEC)
    print('card: %d MB' % (total * SEC >> 20))


def check(p):
    size = os.path.getsize(p)
    with open(p, 'rb') as f:
        d = f.read(P_CARD * SEC + SEC)
        f.seek(size - 33 * SEC)
        tail = f.read()
    for name, blk, arr in (('first', d[SEC:2 * SEC], None), ('second', tail[32 * SEC:], tail[:32 * SEC])):
        h = bytearray(blk[:92])
        crc, = struct.unpack('<I', h[16:20])
        h[16:20] = b'\0' * 4
        if h[:8] != b'EFI PART' or zlib.crc32(bytes(h)) != crc:
            die('%s partition table header is wrong' % name)
        elba, n, sz, acrc = struct.unpack('<QIII', h[72:92])
        a = arr if arr is not None else d[elba * SEC:elba * SEC + n * sz]
        if zlib.crc32(a) != acrc:
            die('%s partition table is wrong' % name)
    for name, a, b, _ in entries(d):
        print('  %-14s %9d .. %9d  %6.1f MB' % (name, a, b, (b - a + 1) / 2048))
    if d[BOOT0 * SEC + 4:BOOT0 * SEC + 12] != b'eGON.BT0' or d[32800 * SEC:32800 * SEC + 13] != b'sunxi-package':
        die('boot loader missing')
    # boot0's own checksum: the sum of all words with 0x5F0A6C39 in the checksum field
    b0 = bytearray(d[BOOT0 * SEC:])
    chk, ln = struct.unpack('<II', b0[12:20])
    b0 = b0[:ln]
    struct.pack_into('<I', b0, 12, 0x5F0A6C39)
    if sum(struct.unpack('<%dI' % (ln // 4), b0)) & 0xFFFFFFFF != chk:
        die('first boot loader damaged')
    page, kernel, rd, _, _ = boot_parts(d[P_BOOT[0] * SEC:(P_BOOT[1] + 1) * SEC])
    if kernel[56:60] != b'ARMd':
        die('no ARM64 kernel')
    raw = zlib.decompress(rd, 31)
    if raw[:6] != b'070701' or b'TRAILER!!!' not in raw[-1024:]:
        die('memory file system damaged')
    print('  boot loader, kernel (%d bytes) and memory file system (%d bytes) are in place' % (len(kernel), len(raw)))


# ---------------------------------------------------------------- update file
def kbu(files, version, out):
    if not re.fullmatch(r'[A-Za-z0-9._-]+', version):
        die('bad version name')
    names = []
    for dp, dn, fn in os.walk(files):
        dn.sort()
        names += [os.path.relpath(os.path.join(dp, n), files) for n in fn]
    names.sort()
    info = ('format=1\ndevice=rg-cubexx\nversion=%s\n' % version).encode()
    sums = '%s  kbu.txt\n' % hashlib.sha256(info).hexdigest()
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode='w', format=tarfile.USTAR_FORMAT) as t:
        tar_add(t, 'kbu.txt', info)
        for n in names:
            p = os.path.join(files, n)
            if os.path.islink(p) or n == 'init':
                die('%s cannot be part of an update' % n)
            sums += '%s  files/%s\n' % (hashlib.sha256(read(p)).hexdigest(), n)
        tar_add(t, 'SHA256SUMS', sums.encode())
        for n in names:
            p = os.path.join(files, n)
            tar_add(t, 'files/' + n, read(p), 0o755 if os.stat(p).st_mode & 0o100 else 0o644)
    with open(out, 'wb') as f:
        with gzip.GzipFile('', 'wb', 9, f, EPOCH) as g:
            g.write(raw.getvalue())
    print('update %s: %d files, %d bytes' % (version, len(names), os.path.getsize(out)))


if __name__ == '__main__':
    cmds = {'base': base, 'cpio': cpio, 'boot': boot, 'logo': logo, 'disk': disk, 'check': check, 'kbu': kbu}
    if len(sys.argv) < 2 or sys.argv[1] not in cmds:
        sys.exit(__doc__)
    cmds[sys.argv[1]](*sys.argv[2:])
