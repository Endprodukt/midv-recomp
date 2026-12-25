# rush_syms.py <sfrush.img> <sfrushrk.ram> [> names.txt]
#
# San Francisco Rush's hard disk holds the game's program as an ELF file with its symbol table (3,060 names: functions
# and variables; found 25 December 2026), and runs it word for word. The Rock runs a program without names; the ELF file on
# its disk (stripped) is another build than the one that runs, so its memory is taken instead (8 MB: calspeed_headless
# --ver sfrushrk-1.2 --frames 2000 --ram-out). Most of the code is the same source. This carries the names over: functions by their instructions (addresses left out), what is left by the calls
# in the order they appear in functions already paired and by a similarity of the code, variables by the addresses the
# paired functions' instructions make. Output, a line a name: "<Rush address> <The Rock address or -------- > <name>
# <how>": E the same code, C from the calls, S similar (with the share of equal instructions), V a variable (votes).
# The image is the disk as plain sectors, from the user's own CHD: chdman extracthd -i sfrush.chd -o sfrush.img
import os, sys, struct, difflib
from collections import defaultdict, Counter

def elf(path):
    if os.path.getsize(path) == 0x800000:   # (the memory: the code lies in 0x10000 to 0xDB000, after it tables)
        with open(path, 'rb') as f: m = f.read(0xdb000)
        return struct.unpack('<%dI' % (len(m) // 4), m), []
    with open(path, 'rb') as f:
        at = 0
        while True:
            f.seek(at); s = f.read(8)
            if len(s) < 8: raise SystemExit('no program on ' + path)
            if s[:4] == b'\x7fELF' and s[4] == 1: break
            at += 512
        f.seek(at); m = f.read(0x400000)
    so = struct.unpack('<I', m[32:36])[0]; es, n, _ = struct.unpack('<HHH', m[46:52])
    S = [struct.unpack('<10I', m[so + i * es:so + i * es + 40]) for i in range(n)]
    text = [s for s in S if s[1] == 1][0]
    code = struct.unpack('<%dI' % (text[5] // 4), m[text[4]:text[4] + text[5] // 4 * 4])
    names = []
    for s in S:
        if s[1] == 2:
            st = S[s[6]][4]
            for i in range(s[5] // 16):
                nm, val, sz, info, oth, shn = struct.unpack('<IIIBBH', m[s[4] + i * 16:s[4] + i * 16 + 16])
                a = st + nm
                if nm and val: names.append((val, m[a:m.find(b'\0', a, a + 256)].decode('latin1')))
    return code, sorted(set(names))

BASE = 0x80000000
def sx(v): return v - 0x10000 if v & 0x8000 else v

def starts(code, extra):
    # function starts: what JAL calls, and what follows a JR RA with its delay slot
    n = len(code); s = set(extra)
    for i, w in enumerate(code):
        if w >> 26 == 3:
            t = (w & 0x3ffffff) << 2
            if t // 4 < n: s.add(t // 4)
    for i, w in enumerate(code):
        if w == 0x03e00008:
            j = i + 2
            while j < n and code[j] == 0: j += 1
            if j < n: s.add(j)
    return sorted(s)

def norm(w):
    op = w >> 26
    if op in (2, 3): return op << 26
    if op == 0x0f: return w & 0xffff0000            # LUI: the address' high part
    if op == 9 or op == 0x0d: return w & 0xffff0000 if (w >> 21) & 31 not in (29, 0) else w   # ADDIU / ORI of an address
    if 0x20 <= op < 0x40 and (w >> 21) & 31 == 1: return w & 0xffff0000                       # off AT: an address
    return w
def loose(w):
    op = w >> 26
    return (op, w & 0x3f) if op in (0, 0x11, 0x1c) else (op, 0)

def functions(code, names):
    st = starts(code, [(a - BASE) // 4 for a, _ in names if BASE <= a < BASE + 4 * len(code) and a % 4 == 0])
    return [(s, st[i + 1] if i + 1 < len(st) else len(code)) for i, s in enumerate(st)]

def trim(code, f):
    s, e = f
    while e > s and code[e - 1] == 0: e -= 1
    return s, e

def addresses(code, s, e):
    # the addresses the code makes: LUI, then ADDIU / a load or store with that register
    out = []; hi = {}
    for i in range(s, e):
        w = code[i]; op = w >> 26; rs = (w >> 21) & 31; rt = (w >> 16) & 31
        if op == 0x0f: hi[rt] = (w & 0xffff) << 16; out.append(None); continue
        v = None
        if (op == 9 or op >= 0x20) and rs in hi: v = (hi[rs] + sx(w & 0xffff)) & 0xffffffff
        if op == 0 and w & 0x3f == 0x21 and (rs in hi or rt in hi):   # ADDU at, at, index: the address stays in it
            rd = (w >> 11) & 31; hi[rd] = hi.get(rs, hi.get(rt)); out.append(None); continue
        if op == 9 and rt in hi and rt != rs: del hi[rt]
        elif op == 9 and rt == rs and rt in hi: hi[rt] = v
        out.append(v)
    return out

def main():
    A, names = elf(sys.argv[1]); B, _ = elf(sys.argv[2])
    fa = [trim(A, f) for f in functions(A, names)]; fb = [trim(B, f) for f in functions(B, [])]
    fa = [f for f in fa if f[1] > f[0]]; fb = [f for f in fb if f[1] > f[0]]
    by_a = {f[0]: f for f in fa}; by_b = {f[0]: f for f in fb}
    pair = {}; back = {}; how = {}
    def put(a, b, h):
        if a in pair or b in back: return False
        pair[a] = b; back[b] = a; how[a] = h; return True
    # 1. the same code, once in each
    ha = defaultdict(list); hb = defaultdict(list)
    for s, e in fa: ha[tuple(norm(w) for w in A[s:e])].append(s)
    for s, e in fb: hb[tuple(norm(w) for w in B[s:e])].append(s)
    for k, v in ha.items():
        if len(k) >= 4 and len(v) == 1 and len(hb.get(k, ())) == 1: put(v[0], hb[k][0], 'E')
    def aligned(a, b):
        sa, ea = by_a[a]; sb, eb = by_b[b]
        x = [loose(w) for w in A[sa:ea]]; y = [loose(w) for w in B[sb:eb]]
        if x == y: return [(sa, sb, len(x))]
        return [(sa + m.a, sb + m.b, m.size) for m in difflib.SequenceMatcher(None, x, y, autojunk=False).get_matching_blocks() if m.size]
    def ratio(a, b):
        sa, ea = by_a[a]; sb, eb = by_b[b]
        la, lb = ea - sa, eb - sb
        if min(la, lb) * 3 < max(la, lb): return 0.0
        same = sum(n for _, _, n in aligned(a, b))
        return 2.0 * same / (la + lb)
    # 2. the calls in paired functions, 3. the neighbours of paired ones (the sources are linked in much the same order)
    done = set()
    for rnd in range(12):
        new = 0
        for a in list(pair):
            if a in done: continue
            done.add(a)
            for pa, pb, n in aligned(a, pair[a]):
                for i in range(n):
                    w, v = A[pa + i], B[pb + i]
                    if w >> 26 == 3 and v >> 26 == 3:
                        ta, tb = w & 0x3ffffff, v & 0x3ffffff
                        if ta in by_a and tb in by_b and ta not in pair and tb not in back:
                            r = ratio(ta, tb)
                            if r > 0.5 and put(ta, tb, 'C%02d' % int(r * 99)): new += 1
        ka = [f[0] for f in fa]; kb = [f[0] for f in fb]; ib = {s: i for i, s in enumerate(kb)}
        for i, a in enumerate(ka):
            if a not in pair: continue
            for d in (1, -1):
                i2, j2 = i + d, ib[pair[a]] + d
                if 0 <= i2 < len(ka) and 0 <= j2 < len(kb) and ka[i2] not in pair and kb[j2] not in back:
                    r = ratio(ka[i2], kb[j2])
                    if r > 0.7 and put(ka[i2], kb[j2], 'S%02d' % int(r * 99)): new += 1
        # (between two paired neighbours: the best of what lies there)
        last = None
        for i, a in enumerate(ka):
            if a in pair:
                if last is not None and i - last > 1:
                    lo, hi = ib[pair[ka[last]]], ib[pair[a]]
                    if lo < hi and hi - lo < 60:
                        for x in ka[last + 1:i]:
                            c = [(ratio(x, y), y) for y in kb[lo + 1:hi] if y not in back]
                            if c and max(c)[0] > 0.6 and put(x, max(c)[1], 'S%02d' % int(max(c)[0] * 99)): new += 1
                last = i
        if not new: break
    # variables
    votes = defaultdict(Counter)
    for a, b in pair.items():
        sa, ea = by_a[a]; sb, eb = by_b[b]
        xa = addresses(A, sa, ea); xb = addresses(B, sb, eb)
        for pa, pb, n in aligned(a, b):
            for i in range(n):
                u, v = xa[pa - sa + i], xb[pb - sb + i]
                if u and v and u >> 24 == 0x80 and v >> 24 == 0x80: votes[u][v] += 1
    for val, name in names:
        i = (val - BASE) // 4
        if i in pair and val % 4 == 0: print('%08X %08X %s %s' % (val, BASE + 4 * pair[i], name, how[i]))
        elif val in votes:
            (v, c), = votes[val].most_common(1); t = sum(votes[val].values())
            print('%08X %08X %s V%d/%d' % (val, v, name, c, t))
        else: print('%08X -------- %s' % (val, name))

if __name__ == '__main__': sys.exit(main())
