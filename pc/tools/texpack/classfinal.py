# classfinal.py <class.txt> <out.txt> <drawn indices of the "drawn" sheet> <drawn indices of the "photo" sheet>
# Rule: fewer than 48 colours = drawn (fonts, symbols); everything else is a photo, except the pictures picked by eye
# from the review sheets (maps, logos, signs, digits, the HUD), given by their number on the sheet.
import sys
rows = [l.split() for l in open(sys.argv[1])]
pick = {'drawn': set(map(int, sys.argv[3].split(','))), 'photo': set(map(int, sys.argv[4].split(',')))}
final = {}
for cls in ('drawn', 'photo'):
    rs = sorted([r for r in rows if r[1] == cls], key=lambda r: -float(r[3]))
    for i, r in enumerate(rs):
        final[r[0]] = 'drawn' if (int(r[2]) < 48 or i in pick[cls]) else 'photo'
with open(sys.argv[2], 'w') as o:
    for f in sorted(final): o.write('%s %s\n' % (f, final[f]))
print(sum(1 for v in final.values() if v == 'photo'), 'photo,', sum(1 for v in final.values() if v == 'drawn'), 'drawn')