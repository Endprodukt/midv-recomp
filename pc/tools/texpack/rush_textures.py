# rush_textures.py <disk.img> <out folder>
#
# Every texture of San Francisco Rush, San Francisco Rush The Rock or San Francisco Rush 2049 (both versions) straight
# from the game's hard disk, without playing: what the games' own export (Video page, textures/<game>/dump) writes, under
# the same names, so tex_<hash>.png of any size in textures/<game>/replace is taken for them. pictures.txt has a line a
# picture as the export's, and after "from" the disk's folders that hold it (tracks, cars and their colours). The frames
# of the films (attract mode, Rush 2049's turning cars, its gear lever: thousands) go into <out folder>/movies. A second disk into the
# same folder adds to it: Rush 2049's two versions share textures/rush2049.
# The image is the disk as plain sectors, from the user's own CHD (the first 3 GB hold everything):
#   chdman extracthd -i sfrush.chd -o sfrush.img [-ib 3221225472]
#
# The disk (found 26 December 2026; docs/RUSH.md, "The textures on the disk"): sector 1 is the home block (FEEDF00D),
# its word 17 the index's header (F00DFACE); the index has three sector numbers a file (copies), the first is the file's
# header (C0EDBABE: size, type, then runs of sectors). File 2 is the root folder; an entry is a file number (24 bits), a
# generation, the name's length and the name. A folder with models has objects.rom and textures.rom:
#   objects.rom: +60 models, +64 textures, +68 the models (8C bytes each), then the textures (50 bytes each):
#   first and last level, format, TMU (bytes), width, height (u16), place in textures.rom, ..., +14 tLOD, +20 NCC table
# textures.rom has the levels one after the other, as the program copies them into the TMU's memory; Rush and The Rock
# (their objects.rom starts with the name "textures.rom") with the bytes of 16-bit texels the other way round.
import os, struct, sys, mmap
from collections import defaultdict
import numpy as np
from PIL import Image

class Disk:
    def __init__(s, path):
        s.f = open(path, 'rb'); s.m = mmap.mmap(s.f.fileno(), 0, access=mmap.ACCESS_READ)
        home = s.words(1)
        if home[0] != 0xFEEDF00D: raise SystemExit(path + ' is not such a disk')
        index = s.body(home[17], 0xF00DFACE)
        s.at = [struct.unpack_from('<I', index, i)[0] for i in range(0, len(index) - 11, 12)]
        s.files = dict(s.walk(2, ''))
    def words(s, sector):
        b = s.m[sector * 512:(sector + 1) * 512]
        if len(b) < 512: raise SystemExit('the image ends before the end of its files: extract more of the disk')
        return struct.unpack('<128I', b)
    def body(s, sector, magic=0xC0EDBABE):
        w = s.words(sector)
        if w[0] != magic: raise SystemExit('no file header at sector %d' % sector)
        b = b''.join(s.m[w[i] * 512:(w[i] + w[i + 1]) * 512] for i in range(6, 46, 2) if w[i + 1])
        if len(b) < w[1]: raise SystemExit('the image ends before the end of its files: extract more of the disk')
        return b[:w[1]]
    def walk(s, folder, path):
        b = s.body(s.at[folder]); o = 0
        while o + 5 <= len(b) and b[o:o + 5] != b'\0' * 5:
            f = struct.unpack_from('<I', b, o)[0] & 0xffffff; n = b[o + 4] or 256
            name = b[o + 5:o + 5 + n].split(b'\0')[0].decode('latin1'); o += 5 + n
            if name in ('.', '..'): continue
            if s.words(s.at[f])[3] >> 8 & 15 == 2: yield from s.walk(f, path + '/' + name)
            else: yield path + '/' + name, f
    def read(s, name): return s.body(s.at[s.files[name]])

def sext9(v): return (v & 511) - 512 if v & 256 else v & 511
def ncc(r):   # (rasterizer_palette::compute_ncc)
    colour = [[sext9(r[4 + (iq >> 2)] >> s) + sext9(r[8 + (iq & 3)] >> s) for s in (18, 9, 0)] for iq in range(16)]
    return struct.pack('<256I', *[0xff000000 | sum(min(255, max(0, y + v)) << s for v, s in zip(c, (16, 8, 0)))
                                  for y in struct.pack('<4I', *r[:4]) for c in colour])

def largest(t):   # what the TMU reads as the texture's largest level (VoodooTexRepl::texture)
    fmt = t[2]; w, h, at = struct.unpack_from('<HHI', t, 4); lod = struct.unpack_from('<I', t, 0x14)[0]
    texel = 1 if fmt < 8 else 2
    mask = 0x1ff if not lod >> 19 & 1 else 0x0aa if lod >> 18 & 1 else 0x155
    top = (lod & 63) >> 2; top += ~mask >> top & 1
    W = H = 256
    if lod >> 20 & 1: H >>= lod >> 21 & 3
    else: W >>= lod >> 21 & 3
    for l in range(t[0], top): at += w * h * texel; w >>= 1; h >>= 1
    return (fmt, w, h, at, w * h * texel) if (w, h) == (max(W >> top, 1), max(H >> top, 1)) else None

M64 = (1 << 64) - 1
def names(pictures):   # VoodooTexRepl::picture's hash, for all pictures of one size at once
    def fnv(h, blobs):
        h = np.array(h, dtype=np.uint64); a = np.frombuffer(b''.join(blobs), np.uint8).reshape(len(blobs), -1)
        for i in range(a.shape[1]): h ^= a[:, i]; h *= np.uint64(0x100000001b3)
        return h
    groups = defaultdict(list); out = {}
    for p in pictures: groups[len(p[3]), len(p[4])].append(p)
    for ps in groups.values():
        h = fnv([0xcbf29ce484222325] * len(ps), [struct.pack('<3Q', *p[:3]) for p in ps])
        h = fnv(h, [p[3] for p in ps])
        if ps[0][4]: h = fnv(h, [p[4] for p in ps])
        for p, x in zip(ps, h): out[p] = int(x)
    return out

def rgba(p):   # as the rasterizer decodes it
    fmt, w, h, raw, lut = p
    v = np.frombuffer(raw, np.uint8 if fmt < 8 else '<u2').astype(np.uint32); full = np.full_like(v, 255)
    def bits(shift, n):
        x = v >> shift & (1 << n) - 1; r = 0; s = 8 - n
        while s > -n: r = r | (x << s if s >= 0 else x >> -s); s -= n
        return r & 255
    if fmt in (1, 9):
        c = np.frombuffer(lut, '<u4')[v & 255]; ch = [c >> 16 & 255, c >> 8 & 255, c & 255, full if fmt == 1 else v >> 8]
    elif fmt in (0, 8): ch = [bits(5, 3), bits(2, 3), bits(0, 2), full if fmt == 0 else v >> 8]
    elif fmt == 2: ch = [v] * 4
    elif fmt == 3: ch = [v, v, v, full]
    elif fmt == 4: ch = [bits(0, 4)] * 3 + [bits(4, 4)]
    elif fmt == 10: ch = [bits(11, 5), bits(5, 6), bits(0, 5), full]
    elif fmt == 11: ch = [bits(10, 5), bits(5, 5), bits(0, 5), bits(15, 1)]
    elif fmt == 12: ch = [bits(8, 4), bits(4, 4), bits(0, 4), bits(12, 4)]
    elif fmt == 13: ch = [v & 255] * 3 + [v >> 8]
    else: raise SystemExit('format %d is not known from these disks' % fmt)
    return np.stack(ch, 1).astype(np.uint8).reshape(h, w, 4)

def collect(disk):
    found = defaultdict(list); left = defaultdict(int)
    for name in sorted(disk.files):
        folder, _, file = name.rpartition('/')
        if file != 'objects.rom' or folder + '/textures.rom' not in disk.files: continue
        ob = disk.read(name)
        models, n = struct.unpack_from('<II', ob, 0x60) if len(ob) >= 0x68 else (0, 0); o = 0x68 + models * 0x8c
        if not n or o + n * 0x50 > len(ob): left[folder + ': no textures listed'] += 1; continue
        swapped = ob.startswith(b'textures.rom'); tex = disk.read(folder + '/textures.rom')
        for i in range(n):
            t = ob[o + i * 0x50:o + (i + 1) * 0x50]; l = largest(t)
            if not l or l[3] + l[4] > len(tex): left[folder + ': of another size than the TMU reads'] += 1; continue
            fmt, w, h, at, size = l; raw = tex[at:at + size]
            if fmt >= 8 and swapped: raw = np.frombuffer(raw, '<u2').byteswap().tobytes()
            p = (fmt, w, h, raw, ncc(struct.unpack_from('<12I', t, 0x20)) if fmt in (1, 9) else b'')
            if folder not in found[p]: found[p].append(folder)
    return found, left

def write(out, pictures):   # pictures: (texture, its hash, its folders)
    os.makedirs(out, exist_ok=True); index = os.path.join(out, 'pictures.txt'); lines = {}
    if os.path.exists(index):
        for l in open(index):
            head, _, folders = l.strip().partition(' from '); lines[head] = folders.split()
    for p, h, folders in pictures:
        name = 'tex_%016x.png' % h; file = os.path.join(out, name)
        if not os.path.exists(file): Image.fromarray(rgba(p), 'RGBA').save(file)
        l = lines.setdefault('%s tmu 0 base 0 fmt %d size %d %d' % (name, p[0], p[1], p[2]), [])
        l += [f for f in folders if f not in l]
    with open(index, 'w', newline='\n') as o: o.writelines('%s from %s\n' % (k, ' '.join(lines[k])) for k in sorted(lines))
    return len(lines)

if __name__ == '__main__':
    if len(sys.argv) != 3: raise SystemExit('rush_textures.py <disk.img> <out folder>')
    found, left = collect(Disk(sys.argv[1])); hashes = names(found)
    held = defaultdict(int)
    for folders in found.values():
        for f in folders: held[f] += 1
    # (a film is a folder of MOVIES with many pictures; the small ones are displays: the count-down, the radio, the place)
    film = lambda folders: all(f.startswith('/MOVIES') and held[f] >= 40 for f in folders)
    for sub, want in ('', False), ('movies', True):
        n = write(os.path.join(sys.argv[2], sub), [(p, hashes[p], f) for p, f in found.items() if film(f) == want])
        print('%d %s in %s' % (n, 'frames of films' if want else 'textures', os.path.join(sys.argv[2], sub)))
    for k, n in left.items(): print('left out: %s (%d)' % (k, n))
