# classify.py <dump dir> <out.txt>: photo or drawn? per picture, from its visible pixels: how many colours it has and how
# often a pixel equals its right neighbour (drawn art and fonts are flat, digitised photos are not). Writes "file class colours flat".
import sys, os
import numpy as np
from PIL import Image
d, out = sys.argv[1], sys.argv[2]
rows = []
for f in sorted(os.listdir(d)):
    if not f.endswith('.png'): continue
    a = np.asarray(Image.open(os.path.join(d, f)).convert('RGBA')).astype(np.int32)
    vis = a[:, :, 3] > 0
    rgb = (a[:, :, 0] << 16) | (a[:, :, 1] << 8) | a[:, :, 2]
    n = int(vis.sum())
    cols = len(np.unique(rgb[vis])) if n else 0
    both = vis[:, 1:] & vis[:, :-1]
    flat = float((rgb[:, 1:] == rgb[:, :-1])[both].mean()) if both.sum() else 1.0
    cls = 'photo' if (cols >= 48 and flat < 0.45) else 'drawn'
    rows.append((f, cls, cols, flat, a.shape[1], a.shape[0]))
with open(out, 'w') as o:
    for r in rows: o.write('%s %s %d %.3f %d %d\n' % r)
print(sum(1 for r in rows if r[1] == 'photo'), 'photo,', sum(1 for r in rows if r[1] == 'drawn'), 'drawn')