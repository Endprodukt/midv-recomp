# sky_seams.py <textures/<game> folder> [--base <first strip row>] [--model <file>]     (run with chaiNNer's Python)
# World: base 1221 (the default). Cruis'n USA has the same kind of sky (INFIN.ASM: six pictures, 1536 texels round): --base 854.
#
# Cruis'n World's sky is a panorama of six pictures of 256 x 256 that the game draws side by side: the right edge of one
# continues in the left edge of the next, and the sixth in the first. In the texture strip they lie below each other (rows
# BASE + j * 256), so the export has them as pictures of one or two pages, and an upscaler that sees a picture alone invents
# its edges: in the game the seams between the sky's pictures showed.
# This script upscales every page of every sky picture again with what really lies beside it - 48 texels of the picture to
# its left and to its right - and writes the result into the picture's file in upscaled/. (All 14 tracks use the same sky
# texels with their own palettes; the pictures exist twice, with and without the game's sky clean-up. The neighbour is the
# candidate whose edge column continues this page's best.)
import sys, os, glob
import numpy as np, torch, cv2
from spandrel import ModelLoader
import spandrel_extra_arches
spandrel_extra_arches.install()

BASE, STEP, COUNT = 1221, 256, 6      # SKYLOG=1 in the headless program prints them (the same for every track of 2.4)
CTX, K = 48, 4
args = sys.argv[1:]
model_path = r'D:\Chainner\4x_RealisticRescaler_100000_G.pth'
if '--model' in args: i = args.index('--model'); model_path = args[i + 1]; del args[i:i + 2]
if '--base' in args: i = args.index('--base'); BASE = int(args[i + 1]); del args[i:i + 2]   # Cruis'n USA: 854 (sky1..sky6 of INFIN.ASM)
game = args[0]
dump, up = os.path.join(game, 'dump'), os.path.join(game, 'upscaled')

pics = []   # (file, r0, h)
for l in open(os.path.join(dump, 'pictures.txt')):
    f = l.split()
    if len(f) < 6 or l.startswith('#'): continue
    c0, r0, w, h = int(f[1]), int(f[2]), int(f[3]), int(f[4])
    if c0 != 0 or w != 256 or r0 + h <= BASE or r0 >= BASE + STEP * COUNT: continue
    if os.path.exists(os.path.join(dump, f[0])) and os.path.exists(os.path.join(up, f[0])): pics.append((f[0], r0, h))
pics = sorted(set(pics))
lo = {n: cv2.imread(os.path.join(dump, n), cv2.IMREAD_UNCHANGED) for n, _, _ in pics}
for n in lo:
    if lo[n].ndim == 2: lo[n] = cv2.cvtColor(lo[n], cv2.COLOR_GRAY2BGRA)
    if lo[n].shape[2] == 3: lo[n] = cv2.cvtColor(lo[n], cv2.COLOR_BGR2BGRA)

def rows_of(n, r0, h, page):
    """the part of page `page` that picture n holds: (first row in the page, rows, first row in the file)"""
    p0 = BASE + page * STEP
    a, b = max(r0, p0), min(r0 + h, p0 + STEP)
    return (a - p0, b - a, a - r0) if b > a else None

def neighbour(n, r0, h, page, side):
    """the columns beside the page: from the picture whose edge continues this one's best"""
    mine = rows_of(n, r0, h, page)
    q = (page + side) % COUNT
    edge = lo[n][mine[2]:mine[2] + mine[1], -1 if side > 0 else 0, :3].astype(np.float32)
    best, bestd = None, 1e9
    for m, s0, sh in pics:
        there = rows_of(m, s0, sh, q)
        if not there: continue
        # the same rows of the neighbouring page; a row or two it does not have (a page cut short at the picture's end) repeat its edge
        idx = np.clip(np.arange(mine[0], mine[0] + mine[1]), there[0], there[0] + there[1] - 1) - there[0] + there[2]
        if (idx[-1] - idx[0]) < mine[1] - 4: continue
        part = lo[m][idx, :, :3]
        d = float(np.abs(part[:, 0 if side > 0 else -1].astype(np.float32) - edge).mean())
        if d < bestd: best, bestd = part, d
    if best is None: return None, bestd
    return (best[:, :CTX] if side > 0 else best[:, -CTX:]), bestd

model = ModelLoader().load_from_file(model_path).cuda().eval()
done = skipped = 0
worst = 0.0
for n, r0, h in pics:
    hd = cv2.imread(os.path.join(up, n), cv2.IMREAD_UNCHANGED)
    if hd.shape[1] != 256 * K or hd.shape[0] != h * K: skipped += 1; continue
    changed = False
    for page in range(COUNT):
        mine = rows_of(n, r0, h, page)
        if not mine or mine[1] < 32: continue
        left, dl = neighbour(n, r0, h, page, -1)
        right, dr = neighbour(n, r0, h, page, +1)
        if left is None or right is None or max(dl, dr) > 24: continue   # (no picture continues this one: not a sky of a panorama)
        worst = max(worst, dl, dr)
        core = lo[n][mine[2]:mine[2] + mine[1], :, :3]
        strip = np.concatenate([left, core, right], axis=1)[:, :, ::-1].astype(np.float32) / 255
        t = torch.from_numpy(np.ascontiguousarray(strip.transpose(2, 0, 1))).unsqueeze(0).cuda()
        t = torch.nn.functional.pad(t, (0, 0, 16, 16), mode='reflect')
        with torch.no_grad(): o = model(t)
        o = o[:, :, 16 * K:(16 + mine[1]) * K, CTX * K:(CTX + 256) * K].squeeze(0).clamp(0, 1).cpu().numpy().transpose(1, 2, 0)
        hd[mine[2] * K:(mine[2] + mine[1]) * K, :, :3] = np.clip(o[:, :, ::-1] * 255 + 0.5, 0, 255).astype(np.uint8)
        changed = True; done += 1
    if changed: cv2.imwrite(os.path.join(up, n), hd)
print('%d sky pictures at rows %d..%d; %d pages upscaled with their neighbours (worst edge difference %.1f/255); %d files skipped' %
      (len(pics), BASE, BASE + STEP * COUNT - 1, done, worst, skipped))
