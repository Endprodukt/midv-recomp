# mkpack_cs.py <textures/calspeed folder> [--from upscaled|dump] [--size 512] [--texconv <texconv.exe>]
#
# Builds textures/calspeed/replace/pack.ctp, California Speed's texture pack (22 December 2026), from the pictures in
# upscaled/ (tex_<hash>.png, the names of the export). The game takes a replacement picture as a layer of its own, over
# the whole texture (src/video/voodoo_texrepl.cpp), so the pack is Cruis'n Exotica's file (mkpack_exo.py describes it)
# with one picture a layer, each resampled to --size x --size, and no places:
#   "CTPZ", version 1, format 1 (BC7), L, layers, levels, pictures (= layers), places (0)   (u32 each)
#   per picture: hash (u64, the file name), layer (u16), log2 L twice (u8), 0, 0 (u8), 2 bytes pad
#   per layer:   u32 size + zlib stream of the BC7 blocks (L * L bytes, then every smaller level down to 4 x 4)
# BC7 is a byte a pixel: 1,561 pictures of 512 x 512 with their levels are 520 MB of graphics memory (as PNGs, 2.2 GB).
import sys, os, struct, zlib, subprocess, tempfile, shutil, time
from PIL import Image

args = sys.argv[1:]
def opt(name, default):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
texconv = opt('--texconv', r'D:\Chainner\resources\src\texconv\texconv.exe')
source = opt('--from', 'upscaled')
L = int(opt('--size', '512'))
game = args[0]
src, out = os.path.join(game, source), os.path.join(game, 'replace', 'pack.ctp')
names = sorted(n for n in os.listdir(src) if len(n) == 24 and n.startswith('tex_') and n.endswith('.png'))
if not names or len(names) > 2048: sys.exit('%d pictures in %s (1 to 2048)' % (len(names), src))
MIPS = L.bit_length() - 2            # down to 4 x 4 (a BC7 block)
total = sum((L >> l) ** 2 for l in range(MIPS))
print('%d pictures, layers of %d x %d, %d levels, %.0f MB of graphics memory' % (len(names), L, L, MIPS, len(names) * total / 1048576), flush=True)
t0 = time.time()
tmp = tempfile.mkdtemp(prefix='ctpz_')
try:
    files = []
    for i, n in enumerate(names):
        im = Image.open(os.path.join(src, n)).convert('RGBA')
        # (smaller: an average over the source pixels; larger: bilinear - the rule of the game's PNG loader)
        if im.size != (L, L): im = im.resize((L, L), Image.BOX if im.size[0] >= L and im.size[1] >= L else Image.BILINEAR)
        files.append(os.path.join(tmp, 'l%04d.png' % i))
        im.save(files[-1], compress_level=1)
    for b in range(0, len(files), 64):
        r = subprocess.run([texconv, '-nologo', '-y', '-f', 'BC7_UNORM', '-m', str(MIPS), '-srgbi', '-srgbo', '-sepalpha', '-keepcoverage', '0.5', '-o', tmp] + files[b:b + 64], capture_output=True)
        if r.returncode: sys.exit('texconv failed: ' + (r.stdout + r.stderr).decode(errors='replace')[-800:])
    print('BC7 encoded, %.0f s' % (time.time() - t0), flush=True)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out + '.tmp', 'wb') as o:
        o.write(b'CTPZ' + struct.pack('<7I', 1, 1, L, len(names), MIPS, len(names), 0))
        for i, n in enumerate(names):
            o.write(struct.pack('<QH4B2x', int(n[4:20], 16), i, L.bit_length() - 1, L.bit_length() - 1, 0, 0))
        for i in range(len(names)):
            d = open(os.path.join(tmp, 'l%04d.dds' % i), 'rb').read()
            assert d[:4] == b'DDS ' and d[84:88] == b'DX10', 'unexpected DDS header'
            assert struct.unpack('<I', d[128:132])[0] in (98, 99), 'not BC7'
            blocks = d[148:148 + total]
            assert len(blocks) == total and len(d) == 148 + total, 'unexpected DDS size %d' % len(d)
            z = zlib.compress(blocks, 6)
            o.write(struct.pack('<I', len(z))); o.write(z)
    os.replace(out + '.tmp', out)
    print('%s: %.0f MB, %.0f s' % (out, os.path.getsize(out) / 1048576, time.time() - t0))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
