# mkpack_cs.py <texwork/<game> folder> [--from upscaled|dump] [--size 512] [--texconv <texconv.exe>]
#
# Builds <folder>/replace/pack.ctp, the texture pack of a game on a Voodoo board (California Speed 22 December 2026, the Rush
# games 26 December), from the pictures in upscaled/ (tex_<hash>.png, the names of the export). The game takes a replacement
# picture as a layer of its own, over the whole texture (src/video/voodoo_texrepl.cpp). A graphics card takes 2048 layers an
# array, so there are up to four arrays, by the pictures' shape: --size x --size, half as high, half as wide, half of both.
#   "CTPZ", version 2, format 1 (BC7), arrays, pictures, 0, 0, 0   (u32 each)
#   per array:   width, height, layers, levels (u32 each)
#   per picture: hash (u64, the file name), 8 bytes 0; in the order of the arrays and their layers
#   per picture: u32 size + zlib stream of the BC7 blocks (width * height bytes, then every smaller level down to a side of 4)
# BC7 is a byte a pixel. (Version 1, one array of square layers, is still read.)
import sys, os, struct, zlib, subprocess, tempfile, shutil, time
from concurrent.futures import ThreadPoolExecutor
from PIL import Image

args = sys.argv[1:]
def opt(name, default):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
texconv = opt('--texconv', r'D:\Chainner\resources\src\texconv\texconv.exe')
source = opt('--from', 'upscaled')
L = int(opt('--size', '512'))
game = args[0]
src, out = os.path.join(game, source), os.path.join(game, 'replace', 'pack.ctp')
names = sorted(n for n in os.listdir(src) if len(n) == 24 and n.startswith('tex_') and n.endswith('.png'))
arrays = [[] for _ in range(4)]
for n in names:
    with Image.open(os.path.join(src, n)) as im: w, h = im.size
    k = (0 if h > L // 2 else 1) + (0 if w > L // 2 else 2)
    # (an array that is full gives to a larger shape)
    arrays[next((j for j in ([0], [1, 0], [2, 0], [3, 1, 2, 0])[k] if len(arrays[j]) < 2048), 0)].append(n)
shapes = [(L >> (k >> 1), L >> (k & 1)) for k in range(4)]
sets = [(w, h, min(w, h).bit_length() - 2, a) for (w, h), a in zip(shapes, arrays) if a]   # (levels: down to a side of 4, a BC7 block)
if not sets or max(len(a) for _, _, _, a in sets) > 2048: sys.exit('pictures in %s: %s (1 to 2048 of a shape)' % (src, [len(a) for a in arrays]))
total = lambda w, h, levels: sum((w >> l) * (h >> l) for l in range(levels))
print('%d pictures: %s, %.0f MB of graphics memory' % (len(names), ', '.join('%d of %d x %d' % (len(a), w, h) for w, h, _, a in sets),
      sum(len(a) * total(w, h, m) for w, h, m, a in sets) / 1048576), flush=True)
t0 = time.time()
tmp = tempfile.mkdtemp(prefix='ctpz_')
def layer(job):
    n, w, h, to = job
    im = Image.open(os.path.join(src, n)).convert('RGBA')
    # (smaller: an average over the source pixels; larger: bilinear - the rule of the game's PNG loader)
    if im.size != (w, h): im = im.resize((w, h), Image.BOX if im.size[0] >= w and im.size[1] >= h else Image.BILINEAR)
    im.save(to, compress_level=1)
def packed(job):
    path, bytes_ = job
    d = open(path, 'rb').read()
    assert d[:4] == b'DDS ' and d[84:88] == b'DX10', 'unexpected DDS header'
    assert struct.unpack('<I', d[128:132])[0] in (98, 99), 'not BC7'
    assert len(d) == 148 + bytes_, 'unexpected DDS size %d' % len(d)
    return zlib.compress(d[148:], 6)
try:
    pool = ThreadPoolExecutor(8)
    done = []
    for k, (w, h, m, a) in enumerate(sets):
        files = [os.path.join(tmp, 'l%d_%04d' % (k, i)) for i in range(len(a))]
        for b in range(0, len(files), 64):
            list(pool.map(layer, [(n, w, h, f + '.png') for n, f in zip(a[b:b + 64], files[b:b + 64])]))
            r = subprocess.run([texconv, '-nologo', '-y', '-f', 'BC7_UNORM', '-m', str(m), '-srgbi', '-srgbo', '-sepalpha', '-keepcoverage', '0.5', '-o', tmp] + [f + '.png' for f in files[b:b + 64]], capture_output=True)
            if r.returncode: sys.exit('texconv failed: ' + (r.stdout + r.stderr).decode(errors='replace')[-800:])
            done += pool.map(packed, [(f + '.dds', total(w, h, m)) for f in files[b:b + 64]])
            for f in files[b:b + 64]: os.remove(f + '.png'); os.remove(f + '.dds')
        print('%d x %d encoded, %.0f s' % (w, h, time.time() - t0), flush=True)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out + '.tmp', 'wb') as o:
        o.write(b'CTPZ' + struct.pack('<7I', 2, 1, len(sets), len(names), 0, 0, 0))
        for w, h, m, a in sets: o.write(struct.pack('<4I', w, h, len(a), m))
        for _, _, _, a in sets:
            for n in a: o.write(struct.pack('<Q8x', int(n[4:20], 16)))
        for z in done: o.write(struct.pack('<I', len(z))); o.write(z)
    os.replace(out + '.tmp', out)
    print('%s: %.0f MB, %.0f s' % (out, os.path.getsize(out) / 1048576, time.time() - t0))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
