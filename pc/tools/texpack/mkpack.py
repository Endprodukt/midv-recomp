# mkpack.py <textures/<game> folder> [--scale 1|2|4] [--from upscaled|dump] [--texconv <texconv.exe>] [--keep] [--each]
#
# Builds textures/<game>/replace/pack.ctp, the texture pack the game loads, from the export (dump/, with pictures.txt)
# and the upscaled pictures (upscaled/, same names). The atlas is laid out like the texture strip: every picture sits at its
# own column, and the pictures that touch each other in the strip (a run) keep their distance in rows, at a common row
# offset, so that a polygon that reads across two of them finds them next to each other. Runs are stacked into layers of
# 1024 strip rows (first fit). A picture seen in several palettes is in the pack once (the least faded variant): the game
# recolours it by the palette in use through the reference colours, which the pack holds as well (one texel each, with
# alpha 255 inside a picture).
#
# File (little endian):
#   "CTP2", version 2, format 1 (BC7), k (pixels per texel), layers, places, hd_w, hd_h, ref_w, ref_h, levels (0 = 1), 0   (12 x u32)
#   per place: c0, r0, w, h (u16), hash of the texels (u64), layer (u16), dy (i16: atlas row = strip row + dy), flags (u8:
#   bit 0 = the export had no see-through texel; drawn with the key, texel 0 of the original decides, not the alpha), 3 bytes pad
#   per layer: u32 size + zlib stream of the BC7 blocks (hd_w * hd_h bytes, then every smaller level); u32 size + zlib stream of the reference colours
#   (ref_w * ref_h * 4 bytes RGBA8)
import sys, os, struct, zlib, subprocess, tempfile, shutil, time
import numpy as np
from PIL import Image
from scipy import ndimage
Image.MAX_IMAGE_PIXELS = None

args = sys.argv[1:]
def opt(name, default):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
texconv = opt('--texconv', r'D:\Chainner\resources\src\texconv\texconv.exe')
force = int(opt('--scale', '0'))
source = opt('--from', 'upscaled')
keep = '--keep' in args
each = '--each' in args   # every picture alone, repeats shared, packed in two dimensions (see below)
if each: args.remove('--each')
if keep: args.remove('--keep')
game = args[0]
dump, src, out = os.path.join(game, 'dump'), os.path.join(game, source), os.path.join(game, 'replace', 'pack.ctp')
REF_H = 1024
classes = {}
if os.path.exists(os.path.join(game, 'classes.txt')):
    classes = dict(l.split()[:2] for l in open(os.path.join(game, 'classes.txt')) if len(l.split()) >= 2)
GAP = 4   # pictures up to this far apart in the strip belong to one run (the export's rule for one picture)

# ---- the pictures: one per place and texel content, the least faded palette variant
ents = []
for l in open(os.path.join(dump, 'pictures.txt')):
    f = l.split()
    if len(f) < 6 or l.startswith('#'): continue
    if not os.path.exists(os.path.join(dump, f[0])): continue
    ents.append((f[0], int(f[1]), int(f[2]), int(f[3]), int(f[4]), int(f[5], 16)))
groups = {}
for e in ents: groups.setdefault(e[1:], []).append(e[0])
pics = []   # (name, c0, r0, w, h, hash)
# Which variant: of those that show nearly as many different colours as the richest (90 %), the one with the most
# contrast. The contrast alone picked palettes that paint most texels one colour: Cruis'n USA's map on the race choice
# came from a variant that is black but for the borders and a few specks (62 colours against 256), and the recolouring
# cannot give back what the base picture never had - the map was speckled (15 December 2026); likewise a stone bridge in
# World from a green-and-black variant, and car sheets from posterised colours.
for key, names in groups.items():
    stats = {}
    for n in set(names):
        a = np.asarray(Image.open(os.path.join(dump, n)).convert('RGBA'))
        vis = a[:, :, 3] > 0
        px = a[:, :, :3][vis]
        stats[n] = (len(np.unique(px.reshape(-1, 3), axis=0)) if vis.any() else 0, float(px.std()) if vis.any() else 0.0)
    most = max(s[0] for s in stats.values())
    best = max((n for n in names if stats[n][0] >= 0.9 * most), key=lambda n: stats[n][1])
    pics.append((best,) + key)
pics.sort(key=lambda p: (p[2], p[1]))
print('%d places, %d pictures (one per texel content)' % (len(ents), len(pics)), flush=True)

# ---- the scale
ratio = 1.0
for p in pics:
    path = os.path.join(src, p[0])
    if os.path.exists(path):
        with Image.open(path) as im: ratio = max(ratio, im.size[0] / p[3], im.size[1] / p[4])
k = 1
while k < 4 and k < ratio - 0.01: k *= 2
if force: k = force
HD_W, HD_H = 256 * k, REF_H * k
# smaller levels of every layer (mipmaps), down to a quarter of the original texel: a texture seen from far away is
# averaged instead of picked pixel by pixel (shimmer). None for a pack at the original resolution.
MIPS = 1 if k == 1 else k.bit_length() + 2

# ---- runs: pictures that touch in the strip, without overlapping (overlapping ones are other tracks' at the same place)
def touches(a, b): return a[1] <= b[1] + b[3] - 1 + 1 + GAP and b[1] <= a[1] + a[3] - 1 + 1 + GAP and a[2] <= b[2] + b[4] - 1 + 1 + GAP and b[2] <= a[2] + a[4] - 1 + 1 + GAP
def overlaps(a, b): return a[1] <= b[1] + b[3] - 1 and b[1] <= a[1] + a[3] - 1 and a[2] <= b[2] + b[4] - 1 and b[2] <= a[2] + a[4] - 1
place = {}    # picture index -> (layer, dy)
shared = set()   # pictures whose place in the atlas is another picture's (--each): not composed again
if each:
    # --each: for a game that loads the same pictures into many rows of its texture memory (seen: 3,700 pictures at 18,468
    # places), so runs laid out like the strip need five times the layers the pack can hold. Every picture stands alone
    # instead, a picture with the same texels at the same column is in the atlas once (each place its own dy), and the
    # pictures are packed in two dimensions at their columns: pictures side by side in the strip may share rows. A polygon
    # that reads across two pictures keeps the original texture.
    # A picture that lies inside a larger one at the same place in the strip, with the same pixels there (colour and
    # see-through), is drawn from the larger one's place in the atlas: its own entry stays (its own texel hash: the game
    # finds it while only it is loaded - a game may load a picture piece by piece, 14 December 2026), its texels are not
    # in the atlas twice. merge.py left such pictures out before, and the game missed them.
    part_of = {}
    cache = {}
    def lo_img(n):
        if n not in cache:
            if len(cache) > 800: cache.clear()
            cache[n] = np.asarray(Image.open(os.path.join(dump, n)).convert('RGBA'))
        return cache[n]
    by_band = {}
    for i, q in enumerate(pics):
        for b in range(q[2] // 256, (q[2] + q[4] - 1) // 256 + 1): by_band.setdefault(b, []).append(i)
    for j, (nj, c0, r0, w, h, _) in enumerate(pics):
        best = -1
        for i in by_band.get(r0 // 256, []):
            ni, C0, R0, W, H, _ = pics[i]
            if i == j or W * H <= w * h or W * H <= (pics[best][3] * pics[best][4] if best >= 0 else 0): continue
            if not (C0 <= c0 and c0 + w <= C0 + W and R0 <= r0 and r0 + h <= R0 + H): continue
            a, b = lo_img(nj), lo_img(ni)[r0 - R0:r0 - R0 + h, c0 - C0:c0 - C0 + w]
            if a.shape != b.shape or not np.array_equal(a[:, :, 3] > 0, b[:, :, 3] > 0): continue
            vis = a[:, :, 3] > 0
            if np.array_equal(a[:, :, :3][vis], b[:, :, :3][vis]): best = i
        if best >= 0: part_of[j] = best
    print('%d pictures drawn from a larger one around them' % len(part_of), flush=True)
    occ = []      # per layer: rows x 256 columns taken (with the 4 texels around a picture the lookup may reach)
    at = {}       # (texels, column, width, height) -> (layer, atlas row)
    order = sorted(range(len(pics)), key=lambda i: (-pics[i][4], -pics[i][3]))
    for i in order:
        if i in part_of: continue
        name, c0, r0, w, h, th = pics[i]
        key = (th, c0, w, h)
        if key in at:
            li, y = at[key]; place[i] = (li, y - r0); shared.add(i); continue
        x0, x1 = max(0, c0 - 4), min(256, c0 + w + 4)
        need = h + 4
        assert need <= REF_H
        done = False
        for li, o in enumerate(occ + [None]):
            if o is None: o = np.zeros((REF_H, 256), bool); occ.append(o)
            busy = o[:, x0:x1].any(axis=1)
            # the first rows (from a multiple of 4) where need rows are free
            free = np.concatenate([[0], np.cumsum(~busy)])
            fits = np.flatnonzero((free[need::4][:(REF_H - need) // 4 + 1] - free[:REF_H - need + 1:4]) == need)
            if len(fits):
                y = int(fits[0]) * 4
                o[y:y + need, x0:x1] = True
                at[key] = (li, y); place[i] = (li, y - r0); done = True
                break
    for j in part_of:
        i = j
        while i in part_of: i = part_of[i]
        place[j] = place[i]; shared.add(j)
    layers = [[(0, int(o.any(axis=1).sum()))] for o in occ]
    runs = list(range(len(pics) - len(shared)))
else:
    parent = list(range(len(pics)))
    members = {i: [i] for i in range(len(pics))}
    def find(i):
        while parent[i] != i: parent[i] = parent[parent[i]]; i = parent[i]
        return i
    for i in range(len(pics)):
        for j in range(i + 1, len(pics)):
            if pics[j][2] > pics[i][2] + pics[i][4] + GAP: break
            if not touches(pics[i], pics[j]) or overlaps(pics[i], pics[j]): continue
            a, b = find(i), find(j)
            if a == b: continue
            if any(overlaps(pics[x], pics[y]) for x in members[a] for y in members[b]): continue
            r0 = min(pics[x][2] for x in members[a] + members[b]); r1 = max(pics[x][2] + pics[x][4] for x in members[a] + members[b])
            if r1 - r0 + 4 > REF_H: continue
            parent[b] = a; members[a] += members.pop(b)
    runs = []
    for root, ms in members.items():
        r0 = min(pics[x][2] for x in ms); r1 = max(pics[x][2] + pics[x][4] for x in ms)
        runs.append((r0, r1, ms))
    runs.sort(key=lambda r: -(r[1] - r[0]))

    # ---- layers: runs stacked by rows, first fit (a run takes its rows across the whole width)
    layers = []   # list of lists of (y0, y1)
    for r0, r1, ms in runs:
        h = r1 - r0
        done = False
        for li, used in enumerate(layers):
            y = 0
            for (u0, u1) in sorted(used):
                if y + h <= u0: break
                y = max(y, (u1 + 4 + 3) & ~3)   # (4 rows between runs: the lookup lets a polygon reach 4 texels past a run)
            if y + h + 4 <= REF_H:
                used.append((y, y + h)); done = True
                for x in ms: place[x] = (li, y - r0)
                break
        if not done:
            layers.append([(0, h)])
            assert h + 4 <= REF_H
            for x in ms: place[x] = (len(layers) - 1, -r0)
if len(layers) > 255: sys.exit('the pack needs %d layers at %dx; 255 is the most' % (len(layers), k) + ('' if each else ' (--each, if the game loads the same pictures into many places)'))
used_rows = sum(u1 - u0 for used in layers for (u0, u1) in used)
print('%d runs in %d layers of %d x %d at %dx (%.0f %% of the layers used); %d MB of graphics memory' %
      (len(runs), len(layers), HD_W, HD_H, k, 100.0 * used_rows / (len(layers) * REF_H), len(layers) * (HD_W * HD_H + 256 * REF_H * 4) / 1e6), flush=True)

# ---- compose
t0 = time.time()
tmp = tempfile.mkdtemp(prefix='ctp')
try:
    by_layer = {}
    for i, (li, dy) in place.items():
        if i not in shared: by_layer.setdefault(li, []).append((i, dy))
    refs = []
    opaque = {}   # picture index -> the export has no see-through pixel (it was only ever seen drawn without the key)
    for li in range(len(layers)):
        hd = np.zeros((HD_H, HD_W, 4), np.uint8)
        ref = np.zeros((REF_H, 256, 4), np.uint8)
        cover = np.zeros((HD_H, HD_W), bool)
        for i, dy in by_layer.get(li, []):
            name, c0, r0, w, h, _ = pics[i]
            path = os.path.join(src, name)
            if not os.path.exists(path): path = os.path.join(dump, name)
            im = Image.open(path).convert('RGBA')
            if im.size != (w * k, h * k): im = im.resize((w * k, h * k), Image.BILINEAR)
            y, x = (r0 + dy) * k, c0 * k
            lo = np.asarray(Image.open(os.path.join(dump, name)).convert('RGBA')).copy()
            opaque[i] = not (lo[:, :, 3] == 0).any()
            # The upscaled transparency may be solid only where the original is, or right next to it (one texel): the
            # alpha model leaves single solid specks out in the see-through part, which showed as black dots in the air
            # beside a cut-out (a wing mirror).
            near = lo[:, :, 3] > 0
            # ...and stray texels of the original itself - single solid texels standing free beside a cut-out, dirt of the
            # artwork (around the Venom's wing mirror) - are left out: groups of one or two texels with nothing around them.
            # Only in photographs (classes.txt): in a font two texels are a colon.
            lab, n = ndimage.label(near, structure=np.ones((3, 3))) if classes.get(name) == 'photo' else (None, 0)
            if n > 1:
                size = np.bincount(lab.ravel())
                small = np.isin(lab, [i for i in range(1, n + 1) if size[i] <= 2])
                if small.any() and (near & ~small).any(): near = near & ~small
            grown = near.copy()
            grown[1:, :] |= near[:-1, :]; grown[:-1, :] |= near[1:, :]; grown[:, 1:] |= near[:, :-1]; grown[:, :-1] |= near[:, 1:]
            p = np.asarray(im).copy()
            p[:, :, 3] = np.where(np.repeat(np.repeat(grown, k, axis=0), k, axis=1), p[:, :, 3], 0)
            hd[y:y + h * k, x:x + w * k] = p
            cover[y:y + h * k, x:x + w * k] = True
            lo[:, :, 3] = 255
            ref[r0 + dy:r0 + dy + h, c0:c0 + w] = lo
        # the pictures' edge pixels repeated 8 texels into the empty rest of the layer: the filtered read at an edge, the
        # gaps a polygon may reach into (see TexRepl::lookup), and the smaller levels (a pixel of the smallest is 4 texels)
        if cover.any() and not cover.all():
            dist, (iy, ix) = ndimage.distance_transform_edt(~cover, return_indices=True)
            fill = (~cover) & (dist <= 8 * k)
            hd[fill] = hd[iy[fill], ix[fill]]
        Image.fromarray(hd).save(os.path.join(tmp, 'l%03d.png' % li), compress_level=1)
        refs.append(zlib.compress(ref.tobytes(), 6))
    # (a picture sharing a place: opaque as the picture drawn there - the same texels, so the same export)
    first = {}
    for i in range(len(pics)):
        if i not in shared: first.setdefault((pics[i][5], pics[i][3], pics[i][4]), i)
    for i in shared: opaque[i] = opaque.get(first.get((pics[i][5], pics[i][3], pics[i][4]), -1), False)
    if each:
        for j in part_of: opaque[j] = not (lo_img(pics[j][0])[:, :, 3] == 0).any()
    print('layers composed, %.0f s' % (time.time() - t0), flush=True)
    r = subprocess.run([texconv, '-nologo', '-y', '-f', 'BC7_UNORM', '-m', str(MIPS), '-srgbi', '-srgbo', '-sepalpha', '-keepcoverage', '0.5', '-o', tmp] +
                       [os.path.join(tmp, 'l%03d.png' % li) for li in range(len(layers))], capture_output=True)
    if r.returncode: sys.exit('texconv failed: ' + (r.stdout + r.stderr).decode(errors='replace')[-800:])
    print('BC7 encoded, %.0f s' % (time.time() - t0), flush=True)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'wb') as o:
        o.write(b'CTP2' + struct.pack('<11I', 2, 1, k, len(layers), len(pics), HD_W, HD_H, 256, REF_H, MIPS, 0))
        for i, (name, c0, r0, w, h, th) in enumerate(pics):
            li, dy = place[i]
            o.write(struct.pack('<4HQHhB3x', c0, r0, w, h, th, li, dy, 1 if opaque.get(i) else 0))
        for li in range(len(layers)):
            d = open(os.path.join(tmp, 'l%03d.dds' % li), 'rb').read()
            assert d[:4] == b'DDS ' and d[84:88] == b'DX10', 'unexpected DDS header'
            fmt = struct.unpack('<I', d[128:132])[0]
            assert fmt in (98, 99), 'not BC7: DXGI format %d' % fmt
            total = sum((HD_W >> l) * (HD_H >> l) for l in range(MIPS))   # BC7: a byte per pixel, the levels one after the other
            blocks = d[148:148 + total]
            assert len(blocks) == total and len(d) == 148 + total, 'unexpected DDS size %d' % len(d)
            z = zlib.compress(blocks, 6)
            o.write(struct.pack('<I', len(z))); o.write(z)
            o.write(struct.pack('<I', len(refs[li]))); o.write(refs[li])
        if each:
            # --each: "FPR2", u32 places, then per place its fingerprint: i16 row (-1: none), u16 0, u32 0, u64 signature. The
            # game finds a picture by it where the pack does not list it (TexRepl::find_by_content): a game may load a picture's
            # parts into whatever rows its loader has free. The row is the picture's row with the most changes from texel to
            # texel; the signature is the polynomial sum(v_i * B^(w-1-i)) mod 2^64, B = 0x100000001b3, over one value per texel
            # of it, v = 1 + (bit 0: the same as the texel to its left - both see-through, or neither and the same colour;
            # bit 1: see-through, only where the place is not opaque); polynomial, so that the game reads it for any columns
            # of a row from one pass over the row.
            o.write(b'FPR2' + struct.pack('<I', len(pics)))
            for i, (name, c0, r0, w, h, th) in enumerate(pics):
                lo = np.asarray(Image.open(os.path.join(dump, name)).convert('RGBA'))
                rgb = (lo[:, :, 0].astype(np.uint32) << 16) | (lo[:, :, 1].astype(np.uint32) << 8) | lo[:, :, 2]
                t = (lo[:, :, 3] == 0) & (not opaque.get(i))
                same = np.zeros(t.shape, bool)
                same[:, 1:] = np.where(t[:, 1:] | t[:, :-1], t[:, 1:] & t[:, :-1], rgb[:, 1:] == rgb[:, :-1])
                changes = (~same[:, 1:]).sum(axis=1) if w > 1 else np.zeros(h, int)
                row, sig = -1, 0
                if changes.max() > 0:
                    row = int(np.argmax(changes))
                    sig = 0
                    for b in (t[row].astype(np.uint8) * 2 | same[row]).tolist():
                        sig = (sig * 0x100000001b3 + b + 1) & 0xffffffffffffffff
                o.write(struct.pack('<hHIQ', row, 0, 0, sig))
    print('%s: %.0f MB, %.0f s' % (out, os.path.getsize(out) / 1e6, time.time() - t0))
finally:
    if keep: print('kept', tmp)
    else: shutil.rmtree(tmp, ignore_errors=True)
