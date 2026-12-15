# mkpack_exo.py <textures/exotica folder> [--from upscaled|dump] [--mb 2048] [--texconv <texconv.exe>] [--keep]
#
# Builds textures/exotica/replace/pack.ctp, Cruis'n Exotica's texture pack (15 December 2026), from the export (dump/,
# with pictures.txt) and the upscaled pictures (upscaled/, same names; a picture missing there is taken from dump/).
# Exotica has no texture strip: a picture is (start word, format, width, rows, palette) in waveram, so the pack is
# an atlas of its own (src/video/zeus2_texrepl.cpp):
#   * layers of L x L (2048, smaller if no picture needs that much); each picture is resampled into a rectangle whose
#     sides are powers of two (32 up to L) at a place that is a multiple of its size, so that the smaller levels never mix
#     two pictures before a rectangle is 4 texels across. Rectangles go in rows, the tallest first. While the pack would
#     need more than --mb of graphics memory or more than the 2048 layers a graphics card takes, every rectangle is halved;
#   * every place of the export with the hashes of its rows (for a texture the game reads only in part: the game finds
#     the exported picture whose rows it is).
#
# File (little endian):
#   "CTPZ", version 1, format 1 (BC7), L, layers, levels, pictures, places   (u32 each)
#   per picture: hash of the picture (u64, the file name), layer (u16), log2 of the rectangle's width and height (u8 each),
#                its place in rectangles of that size (u8 column, u8 row), 2 bytes pad
#   per place:   start word (u32), format (u16), width (u16), first row (u16), rows (u16), picture (u32), then rows x u32:
#                FNV-1a (32 bit) of each row's RGBA as the game decodes it, see-through texels as 0, 0, 0, 0
#   per layer:   u32 size + zlib stream of the BC7 blocks (L * L bytes, then every smaller level down to 4 x 4)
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
source = opt('--from', 'upscaled')
budget = int(opt('--mb', '2048'))
keep = '--keep' in args
if keep: args.remove('--keep')
game = args[0]
dump, src, out = os.path.join(game, 'dump'), os.path.join(game, source), os.path.join(game, 'replace', 'pack.ctp')
t0 = time.time()

places, names = [], []
for l in open(os.path.join(dump, 'pictures.txt')):
    f = l.split()
    if len(f) < 10 or f[1] != 'base' or not os.path.exists(os.path.join(dump, f[0])): continue
    places.append((f[0], int(f[2], 16), int(f[4]), int(f[6]), int(f[8]), int(f[9])))
    if f[0] not in names: names.append(f[0])
index = {n: i for i, n in enumerate(names)}
def picture(n):
    p = os.path.join(src, n)
    return Image.open(p if os.path.exists(p) else os.path.join(dump, n)).convert('RGBA')
sizes = []
for n in names:
    with Image.open(os.path.join(src, n) if os.path.exists(os.path.join(src, n)) else os.path.join(dump, n)) as im: sizes.append(im.size)
print('%d places, %d pictures' % (len(places), len(names)), flush=True)

# ---- the layout (the same rule as before the pack, zeus2_texrepl.cpp of 15 December)
def p2(v, lo, hi):
    s = lo
    while s < v and s < hi: s *= 2
    return s
L = 32
while L < max(max(s) for s in sizes) and L < 2048: L *= 2
MIPS = L.bit_length() - 2            # down to 4 x 4 (a BC7 block)
def lay(shift):
    rect = [(p2(max(w >> shift, 1), 32, L), p2(max(h >> shift, 1), 32, L)) for w, h in sizes]
    order = sorted(range(len(names)), key=lambda i: (-rect[i][1], -rect[i][0]))
    pos = [None] * len(names)
    layer = x = y = row = 0
    for i in order:
        w, h = rect[i]
        x = (x + w - 1) // w * w
        if x + w > L: x = 0; y += row; row = 0
        if not row: y = (y + h - 1) // h * h; row = h
        if y + h > L: layer += 1; x = 0; y = 0; row = h
        pos[i] = (layer, x, y); x += w
    return rect, pos, layer + 1
for shift in range(8):
    rect, pos, nlayers = lay(shift)
    mb = nlayers * sum((L >> l) ** 2 for l in range(MIPS)) / 1048576
    if (mb <= budget and nlayers <= 2048) or shift == 7: break
print('%d layers of %d x %d, %d levels, %.0f MB of graphics memory%s' % (nlayers, L, L, MIPS, mb, ', pictures at 1/%d' % (1 << shift) if shift else ''), flush=True)

# ---- the layers
tmp = tempfile.mkdtemp(prefix='ctpz_')
try:
    by_layer = [[] for _ in range(nlayers)]
    for i in range(len(names)): by_layer[pos[i][0]].append(i)
    for li in range(nlayers):
        a = np.zeros((L, L, 4), np.uint8)
        for i in by_layer[li]:
            w, h = rect[i]; _, x, y = pos[i]
            im = picture(names[i])
            # (smaller: an average over the source pixels; larger: bilinear - the rule of the PNG loader before the pack)
            im = im.resize((w, h), Image.BOX if im.size[0] >= w and im.size[1] >= h else Image.BILINEAR)
            a[y:y + h, x:x + w] = np.asarray(im)
        Image.fromarray(a).save(os.path.join(tmp, 'l%04d.png' % li), compress_level=1)
    print('layers composed, %.0f s' % (time.time() - t0), flush=True)
    files = [os.path.join(tmp, 'l%04d.png' % li) for li in range(nlayers)]
    for b in range(0, len(files), 64):
        r = subprocess.run([texconv, '-nologo', '-y', '-f', 'BC7_UNORM', '-m', str(MIPS), '-srgbi', '-srgbo', '-sepalpha', '-keepcoverage', '0.5', '-o', tmp] + files[b:b + 64], capture_output=True)
        if r.returncode: sys.exit('texconv failed: ' + (r.stdout + r.stderr).decode(errors='replace')[-800:])
    print('BC7 encoded, %.0f s' % (time.time() - t0), flush=True)

    # ---- the rows' hashes, from the export (the texels as the game decodes them)
    def row_hashes(n, h):
        a = np.asarray(Image.open(os.path.join(dump, n)).convert('RGBA')).copy()
        a[a[:, :, 3] == 0] = 0
        b = a.reshape(a.shape[0], -1).astype(np.uint32)
        hv = np.full(a.shape[0], 0x811c9dc5, np.uint64)
        for c in range(b.shape[1]):
            hv = ((hv ^ b[:, c]) * 0x01000193) & 0xffffffff
        return hv.astype(np.uint32)[:h]
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out + '.tmp', 'wb') as o:
        o.write(b'CTPZ' + struct.pack('<7I', 1, 1, L, nlayers, MIPS, len(names), len(places)))
        for i, n in enumerate(names):
            w, h = rect[i]; li, x, y = pos[i]
            o.write(struct.pack('<QH4B2x', int(n[4:20], 16), li, w.bit_length() - 1, h.bit_length() - 1, x // w, y // h))
        rows_of = {}
        for n, base, fmt, width, y0, h in places:
            if n not in rows_of: rows_of[n] = row_hashes(n, 1 << 30)
            rh = rows_of[n]
            if len(rh) != h: sys.exit('%s: %d rows in the picture, %d in pictures.txt' % (n, len(rh), h))
            o.write(struct.pack('<I4HI', base, fmt, width, y0, h, index[n]))
            o.write(rh.astype('<u4').tobytes())
        total = sum((L >> l) ** 2 for l in range(MIPS))   # BC7: a byte per pixel, the levels one after the other
        for li in range(nlayers):
            d = open(os.path.join(tmp, 'l%04d.dds' % li), 'rb').read()
            assert d[:4] == b'DDS ' and d[84:88] == b'DX10', 'unexpected DDS header'
            assert struct.unpack('<I', d[128:132])[0] in (98, 99), 'not BC7'
            blocks = d[148:148 + total]
            assert len(blocks) == total and len(d) == 148 + total, 'unexpected DDS size %d' % len(d)
            z = zlib.compress(blocks, 6)
            o.write(struct.pack('<I', len(z))); o.write(z)
    os.replace(out + '.tmp', out)
    print('%s: %.0f MB, %.0f s' % (out, os.path.getsize(out) / 1048576, time.time() - t0))
finally:
    if keep: print('layers kept in', tmp)
    else: shutil.rmtree(tmp, ignore_errors=True)
