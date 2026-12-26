# upscale.py <src dir> <out dir> <hash prefixes, comma separated | all> [model name filter]
# Runs the chosen exported pictures through every model in D:\Chainner; colour through the model, alpha resized apart
# (Lanczos), result always brought to 4x of the source. One folder per model. Run with chaiNNer's own Python.
# Set in the environment (the Rush games, docs/TEXTURES.md): WRAP=auto reads a picture on round its edges where its two sides
# meet; EDGE=n gives the see-through texels next to a cut-out its colours, n deep (their own are magenta, white, black: a
# fringe in the upscale); OUTSCALE=auto keeps pictures with a side of 256 at 2x. A picture that is there already is left. BATCH=n: pictures of one size together, n x 128 x 128 texels at a time.
# HALF=1: half precision.
import sys, os, time, glob
import numpy as np, torch, cv2
from spandrel import ModelLoader, ImageModelDescriptor
import spandrel_extra_arches
spandrel_extra_arches.install()

src, out, pick = sys.argv[1], sys.argv[2], sys.argv[3]
filt = sys.argv[4].lower() if len(sys.argv) > 4 else ''
files = sorted(f for f in os.listdir(src) if f.endswith('.png'))
if pick != 'all':
    pre = [p.upper() for p in pick.split(',')]
    files = [f for f in files if any(f[4:].upper().startswith(p) for p in pre)]
if os.environ.get('LIST'):   # LIST=<file of 'name class'>, CLASS=<class>: only those pictures
    want = {l.split()[0] for l in open(os.environ['LIST']) if l.split()[1] == os.environ['CLASS']}
    files = [f for f in files if f in want]
models = sorted(glob.glob(r'D:\Chainner\*.pth') + glob.glob(r'D:\Chainner\*.safetensors') + glob.glob(r'D:\Chainner\models\HDcube\*.pth')
                + glob.glob(r'D:\Chainner\*GTAV*.onnx'))
models = [m for m in models if filt in os.path.basename(m).lower()]
# (a filter that is a model's whole name is that model alone: "4xHDcube4" is also part of "4xHDcube4Plus-B")
exact = [m for m in models if os.path.splitext(os.path.basename(m))[0].lower() == filt]
if exact: models = exact

def read(f):
    im = cv2.imread(os.path.join(src, f), cv2.IMREAD_UNCHANGED)
    if im.ndim == 2: im = cv2.cvtColor(im, cv2.COLOR_GRAY2BGRA)
    if im.shape[2] == 3: im = cv2.cvtColor(im, cv2.COLOR_BGR2BGRA)
    return im

def edge(im, n):
    im = im.copy(); vis = im[:, :, 3] > 0
    if vis.all() or not vis.any(): return im
    for _ in range(n):
        c = im[:, :, :3].astype(np.float32) * vis[:, :, None]
        k = np.ones((3, 3), np.float32)
        s, w = cv2.filter2D(c, -1, k, borderType=cv2.BORDER_CONSTANT), cv2.filter2D(vis.astype(np.float32), -1, k, borderType=cv2.BORDER_CONSTANT)
        ring = (w > 0.5) & ~vis
        im[ring, :3] = np.clip(s[ring] / w[ring][:, None] + 0.5, 0, 255).astype(np.uint8)
        vis |= ring
    return im

def meets(rgb):   # do the left and the right edge continue each other? (no further apart than neighbouring columns are)
    if rgb.shape[1] < 16: return False
    return np.abs(rgb[:, 0] - rgb[:, -1]).mean() <= 1.25 * np.abs(np.diff(rgb, axis=1)).mean() + 0.004

def run_torch(m, rgb):   # rgb: HxWx3 float 0..1 (RGB)
    return run_many(m, [rgb], *sides(rgb))[0], m.scale

def sides(rgb):   # is it read on round its left and right edge, its upper and lower one?
    if os.environ.get('WRAP') == 'auto': return meets(rgb), meets(rgb.transpose(1, 0, 2))
    return rgb.shape[1] == 256 and bool(os.environ.get('WRAP')), False

def run_many(m, pictures, round_x, round_y):   # pictures of one size
    t = torch.from_numpy(np.stack([p.transpose(2, 0, 1) for p in pictures])).cuda()
    h, w = t.shape[2:]
    pad = 16   # reflect so that the picture's border is not read against black
    mode = 'reflect' if min(h, w) > pad else 'replicate'
    # a picture as wide as the strip repeats sideways (skies, roads, walls): its left edge continues its right one
    t = torch.nn.functional.pad(t, (pad, pad, 0, 0), mode='circular' if round_x else mode)
    t = torch.nn.functional.pad(t, (0, 0, pad, pad), mode='circular' if round_y else mode)
    # (HALF: half precision, the card's memory and time about halved)
    with torch.no_grad(), torch.autocast('cuda', torch.bfloat16, enabled=bool(os.environ.get('HALF'))): o = m(t).float()
    s = m.scale
    o = o[:, :, pad * s:(pad + h) * s, pad * s:(pad + w) * s]
    return list(o.clamp(0, 1).cpu().numpy().transpose(0, 2, 3, 1))

am = ModelLoader().load_from_file(r'D:\Chainner\models\HDcube\4xHDcube-Alpha.pth').cuda().eval() if os.environ.get('ALPHA') else None
for mp in models:
    name = os.path.splitext(os.path.basename(mp))[0]
    od = os.path.join(out, name); os.makedirs(od, exist_ok=True)
    t0 = time.time()
    try:
        if mp.endswith('.onnx'):
            import onnxruntime as ort
            sess = ort.InferenceSession(mp, providers=['CUDAExecutionProvider', 'CPUExecutionProvider'])
            iname = sess.get_inputs()[0].name
            def run(rgb):
                h, w = rgb.shape[:2]; pad = 16
                x = np.pad(rgb, ((pad, pad), (pad, pad), (0, 0)), mode='reflect' if min(h, w) > pad else 'edge')
                o = sess.run(None, {iname: x.transpose(2, 0, 1)[None].astype(np.float32)})[0][0].transpose(1, 2, 0)
                s = o.shape[0] // x.shape[0]
                return np.clip(o[pad * s:(pad + h) * s, pad * s:(pad + w) * s], 0, 1), s
        else:
            m = ModelLoader().load_from_file(mp)
            assert isinstance(m, ImageModelDescriptor)
            m.cuda().eval()
            def run(rgb, m=m): return run_torch(m, rgb)
        if os.environ.get('OUTSCALE') == 'auto': files = [f for f in files if not os.path.exists(os.path.join(od, f))]
        color = lambda im: np.ascontiguousarray(edge(im, int(os.environ.get('EDGE', '0')))[:, :, 2::-1].astype(np.float32) / 255)
        def batched():   # (picture, its upscale), the pictures of one size and the same edges together
            groups = {}
            for f in files:
                im = read(f); rgb = color(im)
                k = (im.shape[:2], *sides(rgb)); g = groups.setdefault(k, []); g.append((f, im, rgb))
                if len(g) >= max(1, int(os.environ['BATCH']) * 16384 // (im.shape[0] * im.shape[1])): yield from flush(k, groups.pop(k))
            for k, g in groups.items(): yield from flush(k, g)
        def flush(k, g):
            torch.cuda.empty_cache()   # (the sizes differ: the blocks kept for the last one fill the card)
            for (f, im, _), o in zip(g, run_many(m, [x[2] for x in g], k[1], k[2])): yield f, im, (o, m.scale)
        one = lambda f: (lambda im: (f, im, run(color(im))))(read(f))
        for f, im, (o, s) in (batched() if os.environ.get('BATCH') else (one(f) for f in files)):
            h, w = im.shape[:2]
            if s != 4: o = cv2.resize(o, (w * 4, h * 4), interpolation=cv2.INTER_LANCZOS4 if s > 4 else cv2.INTER_CUBIC)
            a = cv2.resize(im[:, :, 3], (w * 4, h * 4), interpolation=cv2.INTER_LANCZOS4)
            if am is not None and im[:, :, 3].min() < 255:   # the cut-out's outline through the alpha model: round instead of stepped
                g = im[:, :, 3].astype(np.float32) / 255
                a = np.clip(run_torch(am, np.ascontiguousarray(np.dstack([g, g, g])))[0].mean(axis=2) * 255 + 0.5, 0, 255).astype(np.uint8)
            res = np.dstack([np.clip(o[:, :, ::-1] * 255 + 0.5, 0, 255).astype(np.uint8), a])
            if os.environ.get('OUTSCALE') == '2' or (os.environ.get('OUTSCALE') == 'auto' and max(w, h) >= 256): res = cv2.resize(res, (w * 2, h * 2), interpolation=cv2.INTER_AREA)
            cv2.imwrite(os.path.join(od, f), res)
        print('%-44s x%d  %5.1f s for %d pictures' % (name, s, time.time() - t0, len(files)), flush=True)
    except Exception as e:
        print('%-44s FAILED: %s' % (name, str(e)[:200]), flush=True)
    finally:
        m = None; torch.cuda.empty_cache()
