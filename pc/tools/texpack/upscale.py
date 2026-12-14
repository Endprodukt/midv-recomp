# upscale.py <src dir> <out dir> <hash prefixes, comma separated | all> [model name filter]
# Runs the chosen exported pictures through every model in D:\Chainner; colour through the model, alpha resized apart
# (Lanczos), result always brought to 4x of the source. One folder per model. Run with chaiNNer's own Python.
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

def run_torch(m, rgb):   # rgb: HxWx3 float 0..1 (RGB)
    t = torch.from_numpy(rgb.transpose(2, 0, 1)).unsqueeze(0).cuda()
    h, w = t.shape[2:]
    pad = 16   # reflect so that the picture's border is not read against black
    mode = 'reflect' if min(h, w) > pad else 'replicate'
    # a picture as wide as the strip repeats sideways (skies, roads, walls): its left edge continues its right one
    t = torch.nn.functional.pad(t, (pad, pad, 0, 0), mode='circular' if w == 256 and os.environ.get('WRAP') else mode)
    t = torch.nn.functional.pad(t, (0, 0, pad, pad), mode=mode)
    with torch.no_grad(): o = m(t)
    s = m.scale
    o = o[:, :, pad * s:(pad + h) * s, pad * s:(pad + w) * s]
    return o.squeeze(0).clamp(0, 1).cpu().numpy().transpose(1, 2, 0), s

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
        for f in files:
            im = read(f)
            h, w = im.shape[:2]
            rgb = im[:, :, 2::-1].astype(np.float32) / 255
            o, s = run(np.ascontiguousarray(rgb))
            if s != 4: o = cv2.resize(o, (w * 4, h * 4), interpolation=cv2.INTER_LANCZOS4 if s > 4 else cv2.INTER_CUBIC)
            a = cv2.resize(im[:, :, 3], (w * 4, h * 4), interpolation=cv2.INTER_LANCZOS4)
            if am is not None and im[:, :, 3].min() < 255:   # the cut-out's outline through the alpha model: round instead of stepped
                g = im[:, :, 3].astype(np.float32) / 255
                a = np.clip(run_torch(am, np.ascontiguousarray(np.dstack([g, g, g])))[0].mean(axis=2) * 255 + 0.5, 0, 255).astype(np.uint8)
            res = np.dstack([np.clip(o[:, :, ::-1] * 255 + 0.5, 0, 255).astype(np.uint8), a])
            if os.environ.get('OUTSCALE') == '2': res = cv2.resize(res, (w * 2, h * 2), interpolation=cv2.INTER_AREA)
            cv2.imwrite(os.path.join(od, f), res)
        print('%-44s x%d  %5.1f s for %d pictures' % (name, s, time.time() - t0, len(files)), flush=True)
    except Exception as e:
        print('%-44s FAILED: %s' % (name, str(e)[:200]), flush=True)
    finally:
        m = None; torch.cuda.empty_cache()
