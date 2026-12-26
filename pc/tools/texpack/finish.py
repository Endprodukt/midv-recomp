# finish.py <export folder> <folder with the upscales> : the upscaled pictures brought back to the export's colours, in place
# (the Rush games, 26 December 2026; docs/TEXTURES.md, "The Rush games' packs"). Run it once, after upscale.py.
#  * a model shifts flat colours by a few steps. Black that is no longer 0 shows as a pattern of dots: the Voodoo's dither
#    makes 565 of it. What the upscale's local mean is off by is taken away again, and black stays black;
#  * a picture that is a plain gradient (every row the same, or every column) is resized instead: a model draws its last
#    texel as a hard line, which shows on turning metal letters;
#  * smoke, glows and shadows (a third of the picture or more half see-through) take their transparency from the export,
#    resized: the alpha model is made for cut-outs and gives a cloud corners.
import os, sys
from multiprocessing import Pool
import numpy as np, cv2

def gradient(src):
    # (the 8 bit formats leave a few steps between the rows of one)
    down, across = np.ptp(src, axis=0).max(), np.ptp(src, axis=1).max()
    return min(down, across) == 0 or (min(down, across) <= 16 and max(down, across) >= 64)

def one(job):
    a, b = job
    src, up = cv2.imread(a, cv2.IMREAD_UNCHANGED), cv2.imread(b, cv2.IMREAD_UNCHANGED)
    if src is None or up is None or src.ndim != 3 or src.shape[2] != 4 or up.shape[2] != 4: return 'bad'
    (h, w), (H, W) = src.shape[:2], up.shape[:2]
    if h > 1 and w > 1 and gradient(src):
        cv2.imwrite(b, cv2.resize(cv2.copyMakeBorder(src, 4, 4, 4, 4, cv2.BORDER_WRAP), None, fx=W / w, fy=H / h, interpolation=cv2.INTER_LINEAR)[4 * H // h:4 * H // h + H, 4 * W // w:4 * W // w + W])
        return 'gradient'
    a8 = src[:, :, 3]
    if ((a8 > 16) & (a8 < 240)).sum() * 3 > (a8 > 0).sum() > 0:
        up[:, :, 3] = cv2.resize(a8, (W, H), interpolation=cv2.INTER_CUBIC)
    vis = (src[:, :, 3] > 0).astype(np.float32)
    if not vis.any(): cv2.imwrite(b, up); return 'left'
    o, u = src[:, :, :3].astype(np.float32), up[:, :, :3].astype(np.float32)
    # (the mean over about 5 texels, of the visible ones only)
    mean = lambda x: cv2.GaussianBlur(x * vis[:, :, None], (0, 0), 1.5, borderType=cv2.BORDER_REFLECT_101)
    weight = cv2.GaussianBlur(vis, (0, 0), 1.5, borderType=cv2.BORDER_REFLECT_101)[:, :, None]
    off = np.where(weight > 0.02, mean(o - cv2.resize(u, (w, h), interpolation=cv2.INTER_AREA)) / np.maximum(weight, 0.02), 0)
    u += cv2.resize(off.astype(np.float32), (W, H), interpolation=cv2.INTER_LINEAR)
    black = cv2.dilate(src[:, :, :3].max(axis=2), np.ones((3, 3), np.uint8)) == 0
    u[cv2.resize(black.astype(np.uint8), (W, H), interpolation=cv2.INTER_NEAREST) > 0] = 0
    up[:, :, :3] = np.clip(u + 0.5, 0, 255).astype(np.uint8)
    cv2.imwrite(b, up)
    return 'done'

if __name__ == '__main__':
    src, out = sys.argv[1:3]
    jobs = [(os.path.join(src, f), os.path.join(out, f)) for f in sorted(os.listdir(out)) if f.endswith('.png')]
    with Pool(8) as p: r = p.map(one, jobs, chunksize=32)
    print({k: r.count(k) for k in set(r)})
