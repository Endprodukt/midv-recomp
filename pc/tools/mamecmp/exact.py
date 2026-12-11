# The replay's pictures against MAME's, frame by frame: every one must be equal (README.md).
#   exact.py <ours dir> <mame dir> <from> <to> <out prefix> [clean]
# Prints one RESULT line; writes <out>_sample.png (a MAME picture from the last quarter, to see what was compared) and,
# for the worst frames that differ, <out>_f<frame>.png (ours | MAME | where they differ). "clean" deletes the pictures read.
import os, sys, numpy as np
from PIL import Image
a_dir, b_dir, f0, f1, out = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4]), sys.argv[5]
clean = len(sys.argv) > 6 and sys.argv[6] == "clean"
def pair(f):
    a = np.asarray(Image.open(f"{a_dir}/f{f:06d}.png").convert("RGB"))
    b = np.asarray(Image.open(f"{b_dir}/f{f:06d}.png").convert("RGB"))[:a.shape[0]]   # (MAME adds the lamps below the picture)
    return a, b
bad = []; n = 0; blank = 0; changes = 0; last = None
for f in range(f0, f1):
    try: a, b = pair(f)
    except Exception: continue
    n += 1; blank += int(b.max() == 0)
    if last is None or b.shape != last.shape or (b != last).any(): changes += 1
    last = b
    if a.shape != b.shape: bad.append((f, a.shape[0] * a.shape[1])); continue
    d = int((a != b).any(axis=2).sum())
    if d: bad.append((f, d))
picked = []
for f, d in sorted(bad, key=lambda r: -r[1]):
    if len(picked) >= 3: break
    if all(abs(f - p) > 30 for p in picked): picked.append(f)
for f in picked:
    a, b = pair(f)
    if a.shape != b.shape: continue
    m = (a != b).any(axis=2); v = a // 4; v[m] = (255, 0, 0)
    Image.fromarray(np.concatenate([a, b, v], axis=1)).save(f"{out}_f{f}.png")
try: Image.open(f"{b_dir}/f{f0 + (f1 - f0) * 3 // 4:06d}.png").save(f"{out}_sample.png")
except Exception: pass
print(f"RESULT {os.path.basename(out)}: frames {n}, different pictures in MAME's sequence {changes}, black {blank}, NOT EQUAL {len(bad)}" + (f", worst {sorted(bad, key=lambda r: -r[1])[:5]}, first {bad[:5]}" if bad else ""))
if clean:
    for f in range(f0, f1):
        for d in (a_dir, b_dir):
            try: os.remove(f"{d}/f{f:06d}.png")
            except OSError: pass
