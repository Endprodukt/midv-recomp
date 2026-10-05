# mkpack.py <folder of upscaled PNGs with pictures.txt> <out pack.ctp> [--texconv <texconv.exe>] [--scale 1|2|4|8]
#
# Builds a texture pack file for the game: the pictures are brought to one scale (pixels per texel), packed into layers
# exactly as the game's loader packs loose PNGs (TexRepl::load in pc/src/video/texrepl.cpp), and the layers are stored in
# BC7, the block compression the graphics card reads directly: a quarter of the graphics memory of the loose PNGs, and
# nothing to decode at the start. BC7 is encoded by Microsoft's texconv (DirectXTex), which uses the GPU.
#
# File: 'CTP1', version, format (1 = BC7), layer size, layers, log2(scale), places, 0   (8 x uint32, little endian)
#       per place: c0, r0, w, h (uint16), texel hash, palette hash (uint64), layer (uint16), origin x, y in units of 16
#       pixels (uint8), 4 bytes of padding
#       per layer: compressed size (uint32), zlib stream of the BC7 blocks (size * size bytes)
import sys, os, struct, zlib, subprocess, tempfile, shutil, time
import numpy as np
from PIL import Image
Image.MAX_IMAGE_PIXELS = None

args = sys.argv[1:]
def opt(name, default):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
texconv = opt('--texconv', r'D:\Chainner\resources\src\texconv\texconv.exe')
force = int(opt('--scale', '0'))
src, out = args[0], args[1]
UNIT = 16

ents = []
for l in open(os.path.join(src, 'pictures.txt')):
    f = l.split()
    if len(f) < 6 or l.startswith('#'): continue
    if not os.path.exists(os.path.join(src, f[0])): continue
    ents.append((f[0], int(f[1]), int(f[2]), int(f[3]), int(f[4]), int(f[5], 16), int(f[6], 16) if len(f) > 6 else 0))
files = {}
for e in ents: files.setdefault(e[0], (e[3], e[4]))
names = sorted(files)
ratio = 1.0
sizes = {}
for n in names:
    with Image.open(os.path.join(src, n)) as im: sizes[n] = im.size
    ratio = max(ratio, sizes[n][0] / files[n][0], sizes[n][1] / files[n][1])
k = 1
while k < 8 and k < ratio - 0.01: k *= 2
if force: k = force
res = 4096 if k >= 4 else 2048
units = res // UNIT
# rows of cells, the tallest pictures first (the loader's order)
order = sorted(names, key=lambda n: (-files[n][1], -files[n][0], n))
cell = {}
layer = x = y = rowh = 0
for n in order:
    tw, th = files[n]
    cw, ch = min(units, (tw * k + 8 + UNIT - 1) // UNIT), min(units, (th * k + 8 + UNIT - 1) // UNIT)
    if x + cw > units: x = 0; y += rowh; rowh = 0
    if y + ch > units: layer += 1; x = 0; y = 0; rowh = 0
    cell[n] = (layer, x, y)
    x += cw; rowh = max(rowh, ch)
layers = layer + 1
if layers > 63: sys.exit('the pack needs %d layers at %dx; 63 is the most (use --scale %d)' % (layers, k, k // 2))
print('%d pictures at %dx: %d layers of %d px' % (len(names), k, layers, res), flush=True)

tmp = tempfile.mkdtemp(prefix='ctp')
t0 = time.time()
try:
    by_layer = {}
    for n in names: by_layer.setdefault(cell[n][0], []).append(n)
    for li in range(layers):
        a = np.zeros((res, res, 4), np.uint8)
        for n in by_layer.get(li, []):
            tw, th = files[n]; w, h = tw * k, th * k
            im = Image.open(os.path.join(src, n)).convert('RGBA')
            if im.size != (w, h): im = im.resize((w, h), Image.BILINEAR)
            p = np.asarray(im)
            ox, oy = cell[n][1] * UNIT, cell[n][2] * UNIT
            cw, ch = (w + 8 + UNIT - 1) // UNIT * UNIT, (h + 8 + UNIT - 1) // UNIT * UNIT
            # the picture, its right and bottom edge pixels repeated over the rest of its cell
            p = np.pad(p, ((0, ch - h), (0, cw - w), (0, 0)), mode='edge')[:res - oy, :res - ox]
            a[oy:oy + p.shape[0], ox:ox + p.shape[1]] = p
        Image.fromarray(a).save(os.path.join(tmp, 'l%02d.png' % li), compress_level=1)
    print('layers composed, %.0f s' % (time.time() - t0), flush=True)
    r = subprocess.run([texconv, '-nologo', '-y', '-f', 'BC7_UNORM', '-m', '1', '-srgbi', '-srgbo', '-sepalpha', '-o', tmp] +
                       [os.path.join(tmp, 'l%02d.png' % li) for li in range(layers)], capture_output=True)
    if r.returncode: sys.exit('texconv failed: ' + (r.stdout + r.stderr).decode(errors='replace')[-800:])
    print('BC7 encoded, %.0f s' % (time.time() - t0), flush=True)
    places = [e for e in ents if e[0] in cell]
    lk = k.bit_length() - 1
    with open(out, 'wb') as o:
        o.write(b'CTP1' + struct.pack('<7I', 1, 1, res, layers, lk, len(places), 0))
        for (n, c0, r0, w, h, th, ph) in places:
            li, ux, uy = cell[n]
            o.write(struct.pack('<4H2QH2B4x', c0, r0, w, h, th, ph, li, ux, uy))
        for li in range(layers):
            d = open(os.path.join(tmp, 'l%02d.dds' % li), 'rb').read()
            assert d[:4] == b'DDS ' and d[84:88] == b'DX10', 'unexpected DDS header'
            fmt = struct.unpack('<I', d[128:132])[0]
            assert fmt in (98, 99), 'not BC7: DXGI format %d' % fmt
            blocks = d[148:148 + res * res]
            assert len(blocks) == res * res
            z = zlib.compress(blocks, 6)
            o.write(struct.pack('<I', len(z))); o.write(z)
    print('%s: %.0f MB (%.0f MB of graphics memory), %.0f s' % (out, os.path.getsize(out) / 1e6, layers * res * res / 1e6, time.time() - t0))
finally:
    if '--keep' not in sys.argv: shutil.rmtree(tmp, ignore_errors=True)
    else: print('kept', tmp)
