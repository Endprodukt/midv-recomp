# classsheet.py <dump dir> <class.txt> <class> <out.png> [first] [count]: thumbnails of one class, flattest first, numbered; prints nothing
import sys, os
from PIL import Image, ImageDraw
d, txt, cls, out = sys.argv[1:5]
first = int(sys.argv[5]) if len(sys.argv) > 5 else 0; count = int(sys.argv[6]) if len(sys.argv) > 6 else 9999
rows = [l.split() for l in open(txt)]
rows = [r for r in rows if r[1] == cls]
rows.sort(key=lambda r: -float(r[3]))
rows = rows[first:first + count]
cols, cell = 20, 96
sh = Image.new('RGB', (cols * (cell + 2), ((len(rows) + cols - 1) // cols) * (cell + 12)), (60, 0, 60)); dr = ImageDraw.Draw(sh)
for i, r in enumerate(rows):
    im = Image.open(os.path.join(d, r[0])).convert('RGBA'); im.thumbnail((cell, cell), Image.LANCZOS)
    x, y = (i % cols) * (cell + 2), (i // cols) * (cell + 12)
    sh.paste(im.convert('RGB'), (x, y + 11), im.getchannel('A').point(lambda v: 255 if v > 127 else 0))
    dr.text((x + 1, y), '%d %s %s' % (first + i, r[2], r[3][1:]), fill=(255, 255, 255))
sh.save(out)