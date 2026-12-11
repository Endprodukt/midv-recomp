#!/usr/bin/env python3
"""Turn srcmap.py's symbol list into the table the program looks labels up in.

  mklabels.py <symbols from srcmap.py> <out .inc>

One line per label, sorted by name: { "NAME", 0xADDRESS, 1 for an instruction / 0 for data }. A name the source uses more than once (labels local to a
module, labels made by macros) is left out: it does not say which place is meant.
"""
import sys, collections
rows = [l.split() for l in open(sys.argv[1])]
count = collections.Counter(r[1] for r in rows)
out = sorted((r[1], int(r[0], 16), r[2] == 'code') for r in rows if count[r[1]] == 1)
with open(sys.argv[2], 'w', newline='\n') as f:
    f.write('// Labels of the game\'s original source (original-source/, version 4.4) with their addresses in the program of\n')
    f.write('// ROM 4.4 / 4.5. Generated: tools/srcmap/srcmap.py, then tools/srcmap/mklabels.py. Sorted by name.\n')
    for n, a, code in out:
        f.write('{ "%s", 0x%05X, %d },\n' % (n, a, code))
print(len(out), 'labels')
