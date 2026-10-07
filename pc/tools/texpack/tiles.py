# tiles.py find <textures/<game> folder> <rects file>                      (py -3.10: numpy, Pillow)
# tiles.py upscale <textures/<game> folder> [--model <file>] [--only <name prefix>]   (chaiNNer's Python: torch, spandrel)
#
# A road's surface is one rectangle of texture that every piece of the road repeats: its last row continues in its first.
# In the export that rectangle lies inside a larger picture, with other things above and below it, and an upscaler that
# sees the picture as a whole draws the rectangle's upper and lower edge to fit those neighbours - in the game the road
# then shows a line across it at every piece.
#
# find: from the polygon rectangles of a run through the game (headless, RECTFILE=<file>: first column, first row, width,
# height and the number of times drawn) those that were drawn thousands of times and repeat seamlessly in the exported
# pictures: the difference between the last and the first row (column) is no larger than between rows (columns) inside. Writes <game>/tiles.txt: file, x, y, width, height (within
# the picture, in texels) and v, h or vh for the direction(s).
# upscale: every such rectangle is upscaled again on its own, continued round in its direction(s) and with the picture's
# own texels on the other sides. Of the result only a band at the edges that join (BAND texels, fading inwards) goes into
# the picture's file in upscaled/: rectangles overlap (a road with and without its shoulder), and each must keep its own
# joint without undoing another's. Run it after the pictures are upscaled
# (with the same model) and before mkpack.py.
import sys, os
import numpy as np

mode, game = sys.argv[1], sys.argv[2]
dump, up = os.path.join(game, 'dump'), os.path.join(game, 'upscaled')
MIN, CTX, K = 24, 24, 4
BAND = 10
USES = 4096

def pictures():
    out = []
    for l in open(os.path.join(dump, 'pictures.txt')):
        f = l.split()
        if len(f) < 6 or l.startswith('#'): continue
        if os.path.exists(os.path.join(dump, f[0])): out.append((f[0], int(f[1]), int(f[2]), int(f[3]), int(f[4])))
    return sorted(set(out))

if mode == 'find':
    from PIL import Image
    count = {}
    for l in open(sys.argv[3]):
        f = l.split()
        if len(f) == 5: count[tuple(map(int, f[:4]))] = max(count.get(tuple(map(int, f[:4])), 0), int(f[4]))
    # a surface that is laid piece after piece is drawn thousands of times; a rectangle that merely looks alike at both
    # ends (any part of an even texture does) is not one
    rects = sorted((r for r, n in count.items() if n >= USES and r[2] >= MIN and r[3] >= MIN), key=lambda r: (-count[r], -r[2] * r[3]))
    pics = pictures()
    cache = {}
    def img(n):
        if n not in cache: cache[n] = np.asarray(Image.open(os.path.join(dump, n)).convert('RGBA')).astype(np.float32)
        return cache[n]
    found = {}
    for c0, r0, w, h in rects:
        for n, pc, pr, pw, ph in pics:
            if pc > c0 or pr > r0 or pc + pw < c0 + w or pr + ph < r0 + h: continue
            a = img(n)[r0 - pr:r0 - pr + h, c0 - pc:c0 - pc + w]
            if (a[:, :, 3] == 0).any(): continue                   # a cut-out is not a surface
            a = a[:, :, :3]
            if a.std() < 2.0: continue                             # one colour: nothing to join
            rows = np.abs(a[1:] - a[:-1]).mean(axis=(1, 2)); cols = np.abs(a[:, 1:] - a[:, :-1]).mean(axis=(0, 2))
            v = float(np.abs(a[-1] - a[0]).mean()) <= 1.5 * float(np.median(rows)) + 1.5
            hz = float(np.abs(a[:, -1] - a[:, 0]).mean()) <= 1.5 * float(np.median(cols)) + 1.5
            # (a picture that is the same from top to bottom - a gradient, a wall of one row - joins trivially: needs texture)
            if v and float(np.median(rows)) < 1.0: v = False
            if hz and float(np.median(cols)) < 1.0: hz = False
            if not (v or hz): continue
            found[(n, c0 - pc, r0 - pr, w, h)] = (('v' if v else '') + ('h' if hz else ''), count[(c0, r0, w, h)])
    with open(os.path.join(game, 'tiles.txt'), 'w') as o:
        o.write('# rectangles that repeat seamlessly: file, x, y, width, height (texels within the picture), direction(s)\n')
        # (the least used first: where two of them share texels, the most used has the last word)
        for (n, x, y, w, h), (d, cnt) in sorted(found.items(), key=lambda kv: (kv[0][0], kv[1][1], kv[0][3] * kv[0][4])): o.write('%s %d %d %d %d %s\n' % (n, x, y, w, h, d))
    print('%d rectangles of %d texels or more, %d pictures: %d seamless rectangles in %d pictures (v %d, h %d, both %d)' %
          (len(rects), MIN, len(pics), len(found), len({k[0] for k in found}),
           sum(d[0] == 'v' for d in found.values()), sum(d[0] == 'h' for d in found.values()), sum(d[0] == 'vh' for d in found.values())))
    sys.exit(0)

import torch, cv2
from spandrel import ModelLoader
import spandrel_extra_arches
spandrel_extra_arches.install()
args = sys.argv[3:]
def opt(name, default):
    if name in args:
        i = args.index(name); v = args[i + 1]; args.pop(i + 1); args.pop(i); return v
    return default
model_path = opt('--model', r'D:\Chainner\4x_RealisticRescaler_100000_G.pth')
only = opt('--only', '')
# (photographs only, classes.txt: the model is the photographs')
classes = dict(l.split()[:2] for l in open(os.path.join(game, 'classes.txt')) if len(l.split()) >= 2) if os.path.exists(os.path.join(game, 'classes.txt')) else {}
tiles = {}
for l in open(os.path.join(game, 'tiles.txt')):
    f = l.split()
    if len(f) == 6 and not l.startswith('#') and f[0][4:].startswith(only) and classes.get(f[0], 'photo') == 'photo': tiles.setdefault(f[0], []).append((int(f[1]), int(f[2]), int(f[3]), int(f[4]), f[5]))
model = ModelLoader().load_from_file(model_path).cuda().eval()
done = 0
for n, ts in sorted(tiles.items()):
    lo = cv2.imread(os.path.join(dump, n), cv2.IMREAD_UNCHANGED)
    hd = cv2.imread(os.path.join(up, n), cv2.IMREAD_UNCHANGED)
    if lo is None or hd is None or hd.shape[1] != lo.shape[1] * K: continue
    if lo.ndim == 2: lo = cv2.cvtColor(lo, cv2.COLOR_GRAY2BGR)
    lo3 = lo[:, :, :3]
    H, W = lo3.shape[:2]
    for x, y, w, h, d in ts:   # (in the file's order)
        ys = np.arange(y - CTX, y + h + CTX); xs = np.arange(x - CTX, x + w + CTX)
        ys = (y + (ys - y) % h) if 'v' in d else np.clip(ys, 0, H - 1)     # round the rectangle, or the picture's own texels
        xs = (x + (xs - x) % w) if 'h' in d else np.clip(xs, 0, W - 1)
        strip = lo3[np.ix_(ys, xs)][:, :, ::-1].astype(np.float32) / 255
        t = torch.from_numpy(np.ascontiguousarray(strip.transpose(2, 0, 1))).unsqueeze(0).cuda()
        with torch.no_grad(): o = model(t)
        o = o[:, :, CTX * K:(CTX + h) * K, CTX * K:(CTX + w) * K].squeeze(0).clamp(0, 1).cpu().numpy().transpose(1, 2, 0)
        wy = np.zeros(h * K, np.float32); wx = np.zeros(w * K, np.float32)
        ramp = np.clip(1.0 - np.arange(min(BAND, h // 2) * K) / float(BAND * K), 0, 1)
        if 'v' in d: wy[:len(ramp)] = ramp; wy[-len(ramp):] = np.maximum(wy[-len(ramp):], ramp[::-1])
        ramp = np.clip(1.0 - np.arange(min(BAND, w // 2) * K) / float(BAND * K), 0, 1)
        if 'h' in d: wx[:len(ramp)] = ramp; wx[-len(ramp):] = np.maximum(wx[-len(ramp):], ramp[::-1])
        wgt = np.maximum(wy[:, None], wx[None, :])[:, :, None]
        old = hd[y * K:(y + h) * K, x * K:(x + w) * K, :3].astype(np.float32)
        hd[y * K:(y + h) * K, x * K:(x + w) * K, :3] = np.clip(old * (1 - wgt) + o[:, :, ::-1] * 255 * wgt + 0.5, 0, 255).astype(np.uint8)
        done += 1
    cv2.imwrite(os.path.join(up, n), hd)
print('%d seamless rectangles in %d pictures upscaled round' % (done, len(tiles)))
