# merge.py <out dir> <dump dir> [<dump dir> ...]: the exports of several runs into one folder.
# A file name is the picture's texels and palette, so equal names are equal pictures. A picture that another run saw more of
# (its rectangle lies inside a larger one's, and its visible pixels are the larger one's there) is left out only with
# --drop-parts: the larger one serves its polygons only while all of it is in texture memory, and War Gods loads its
# fighters' pictures piece by piece (leaving them out cost 0.3 % of its polygons, 14 December 2026).
import sys, os, shutil
import numpy as np
from PIL import Image
args = [x for x in sys.argv[1:] if x != '--drop-parts']
drop_parts = len(args) != len(sys.argv) - 1
out, dirs = args[0], args[1:]
os.makedirs(out, exist_ok=True)
ents = {}   # (file, c0, r0) -> line fields
src = {}    # file -> path
for d in dirs:
    p = os.path.join(d, 'pictures.txt')
    if not os.path.exists(p): continue
    for l in open(p):
        f = l.split()
        if len(f) < 6 or l.startswith('#'): continue
        path = os.path.join(d, f[0])
        if not os.path.exists(path): continue
        ents.setdefault((f[0], int(f[1]), int(f[2])), f)
        src.setdefault(f[0], path)
items = [(k, f, int(f[3]), int(f[4])) for k, f in ents.items()]
items.sort(key=lambda t: -(t[2] * t[3]))
cache = {}
def img(name):
    if name not in cache:
        if len(cache) > 600: cache.clear()
        cache[name] = np.asarray(Image.open(src[name]).convert('RGBA'))
    return cache[name]
# rows of the strip -> the kept pictures that touch them (a picture is at most 512 rows)
kept, by_band, dropped = [], {}, 0
for k, f, w, h in items:
    c0, r0 = k[1], k[2]
    inside = False
    for j in [] if not drop_parts else set(by_band.get(r0 // 512, []) + by_band.get((r0 + h - 1) // 512, [])):
        K, F, W, H = kept[j]
        if K[0] == k[0] or not (K[1] <= c0 and c0 + w <= K[1] + W and K[2] <= r0 and r0 + h <= K[2] + H): continue
        a = img(k[0]); b = img(K[0])[r0 - K[2]:r0 - K[2] + h, c0 - K[1]:c0 - K[1] + w]
        if a.shape != b.shape: continue
        va, vb = a[:, :, 3] > 0, b[:, :, 3] > 0
        both = va & vb
        if both.sum() < 0.9 * va.sum() or va.sum() == 0: continue
        if np.array_equal(a[:, :, :3][both], b[:, :, :3][both]): inside = True; break
    if inside: dropped += 1; continue
    kept.append((k, f, w, h))
    for band in range(r0 // 512, (r0 + h - 1) // 512 + 1): by_band.setdefault(band, []).append(len(kept) - 1)
names = set()
with open(os.path.join(out, 'pictures.txt'), 'w', newline='\n') as o:
    o.write('# exported pictures: file, first column and row in the texture strip, width, height, hash of the texels, hash of the palette (0: any)\n')
    for k, f, w, h in kept:
        o.write(' '.join(f[:7]) + '\n'); names.add(k[0])
for n in names:
    if not os.path.exists(os.path.join(out, n)): shutil.copyfile(src[n], os.path.join(out, n))
print('%d runs, %d places, %d kept (%d files, %.1f million texels), %d left out as parts of larger pictures' %
      (len(dirs), len(items), len(kept), len(names), sum(w * h for k, f, w, h in kept) / 1e6, dropped))
