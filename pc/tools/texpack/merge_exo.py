# merge_exo.py <out> <dump> ...: joins Exotica export folders (file names are content hashes: equal name = equal picture)
import sys, os, shutil
out, dirs = sys.argv[1], sys.argv[2:]
os.makedirs(out, exist_ok=True)
lines = {}
for d in dirs:
    p = os.path.join(d, 'pictures.txt')
    if not os.path.exists(p): continue
    for l in open(p):
        f = l.split()
        if not f or l.startswith('#'): continue
        src = os.path.join(d, f[0])
        if not os.path.exists(src): continue
        lines[l.strip()] = 1
        if not os.path.exists(os.path.join(out, f[0])): shutil.copy2(src, os.path.join(out, f[0]))
open(os.path.join(out, 'pictures.txt'), 'w').write('\n'.join(sorted(lines)) + '\n')
print(len({k.split()[0] for k in lines}), 'pictures,', len(lines), 'places')
