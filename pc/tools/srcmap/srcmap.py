#!/usr/bin/env python3
"""Map the game's original source (TMS320C3x assembly, the repository's original-source folder) onto a program ROM.

Reads the modules in the order of the linker command file (CUSA.CMD), expands macros and conditional assembly, lays
out the code sections (.text from 40h, THECODE from C10000h) one word per instruction, and walks the ROM's
disassembly beside it: an instruction has to be the same operation, data words are taken as they are. Where the ROM's
revision differs from the source the walk looks for the place where both agree again.

  srcmap.py <source dir> <disassembly of the ROM (romdis output, from word 0)> [symbols out]

Prints what it found per module; writes "address name kind module line" for every label it could place.
"""
import re, sys, os, collections

CONDS = {'U': 'U', 'LO': 'LO', 'LS': 'LS', 'HI': 'HI', 'HS': 'HS', 'EQ': 'EQ', 'NE': 'NE', 'LT': 'LT', 'LE': 'LE',
         'GT': 'GT', 'GE': 'GE', 'NV': 'NV', 'V': 'V', 'NUF': 'NUF', 'UF': 'UF', 'NLV': 'NLV', 'LV': 'LV',
         'NLUF': 'NLUF', 'LUF': 'LUF', 'ZUF': 'ZUF',
         'Z': 'EQ', 'NZ': 'NE', 'C': 'LO', 'NC': 'HS', 'P': 'GT', 'N': 'LT', 'NN': 'GE'}
THREE = {'ADDC', 'ADDF', 'ADDI', 'AND', 'ANDN', 'ASH', 'CMPF', 'CMPI', 'LSH', 'MPYF', 'MPYI', 'OR', 'SUBB', 'SUBF',
         'SUBI', 'TSTB', 'XOR'}


def canon(mn):
    """one name per operation, for the source's spelling and the disassembler's"""
    mn = mn.upper()
    if mn == 'LDP':
        return 'LDIU'            # the assembler's name for LDIU with the data page as its target
    if mn.endswith('3') and mn[:-1] in THREE:
        return mn[:-1]
    for pre in ('RETS', 'RETI', 'TRAP', 'CALL', 'LDI', 'LDF', 'DB', 'B'):
        if not mn.startswith(pre):
            continue
        rest = mn[len(pre):]
        if pre in ('LDI', 'LDF'):
            return pre + CONDS[rest] if rest in CONDS else mn
        if pre == 'CALL':
            return 'CALL' if rest == '' else ('CALL' + CONDS[rest] if rest in CONDS else mn)
        if pre in ('RETS', 'RETI', 'TRAP'):
            if rest == '':
                return pre + 'U'
            return pre + CONDS[rest] if rest in CONDS else mn
        if pre == 'B' and rest in ('R', 'RD'):
            return mn
        if rest == '':
            return pre + 'U'
        if rest in CONDS:
            return pre + CONDS[rest]
        if rest == 'D':
            return pre + 'UD'
        if rest.endswith('D') and rest[:-1] in CONDS:
            return pre + CONDS[rest[:-1]] + 'D'
        return mn
    return mn


def split_args(s):
    out, cur, depth, q = [], '', 0, None
    for ch in s:
        if q:
            cur += ch
            if ch == q:
                q = None
        elif ch in '"\'':
            q = ch; cur += ch
        elif ch in '([':
            depth += 1; cur += ch
        elif ch in ')]':
            depth -= 1; cur += ch
        elif ch == ',' and depth == 0:
            out.append(cur.strip()); cur = ''
        else:
            cur += ch
    if cur.strip() or out:
        out.append(cur.strip())
    return out


def strip_comment(line):
    q = None
    for i, ch in enumerate(line):
        if q:
            if ch == q:
                q = None
        elif ch in '"\'':
            q = ch
        elif ch == ';':
            return line[:i]
    return line


class Item:
    __slots__ = ('kind', 'tok', 'size', 'labels', 'file', 'line', 'text', 'addr')

    def __init__(self, kind, tok, size, file, line, text):
        self.kind, self.tok, self.size, self.file, self.line, self.text = kind, tok, size, file, line, text
        self.labels = []
        self.addr = None


class Asm:
    def __init__(self, srcdir):
        self.dir = srcdir
        self.names = {f.upper(): f for f in os.listdir(srcdir)}
        self.syms = {}
        self.macros = {}
        self.unknown = collections.Counter()
        self.uniq = 0
        self.sections = collections.defaultdict(list)   # name -> items, in link order
        self.sec = '.text'
        self.pending = []
        self.module = ''
        self.bss = []                                    # (section, label, size, module, line)

    # ---- expressions
    def value(self, expr):
        e = expr.strip()
        e = re.sub(r"'([^']*)'", lambda m: str(sum(ord(c) << (8 * i) for i, c in enumerate(reversed(m.group(1))))), e)
        e = re.sub(r'\b([0-9][0-9A-Fa-f]*)[hH]\b', lambda m: str(int(m.group(1), 16)), e)
        e = re.sub(r'\b([01]+)[bB]\b', lambda m: str(int(m.group(1), 2)), e)
        e = re.sub(r'\b0+([0-9]+)\b', r'\1', e)
        e = e.replace('!=', ' <> ').replace('==', '=').replace('=', '==').replace(' <> ', '!=')
        e = e.replace('<==', '<=').replace('>==', '>=')
        e = re.sub(r'!(?!=)', ' not ', e).replace('&&', ' and ').replace('||', ' or ')

        def sym(m):
            n = m.group(0)
            if n in ('not', 'and', 'or'):
                return n
            if n in self.syms:
                return '(%s)' % self.syms[n]
            if n.upper() in self.syms:
                return '(%s)' % self.syms[n.upper()]
            self.unknown[n] += 1
            return '0'
        e = re.sub(r'[A-Za-z_$][A-Za-z_0-9$]*', sym, e)
        try:
            v = eval(e, {'__builtins__': {}})
            return int(v) if not isinstance(v, float) else v
        except Exception:
            self.unknown['<expr> ' + expr.strip()] += 1
            return 0

    # ---- reading
    def lines_of(self, name):
        real = self.names.get(name.upper())
        if not real:
            self.unknown['<file> ' + name] += 1
            return []
        with open(os.path.join(self.dir, real), 'r', encoding='latin-1') as f:
            return [(real, i + 1, l.rstrip('\r\n')) for i, l in enumerate(f)]

    def module_file(self, name):
        self.module = name.upper()
        self.sec = '.text'
        self.pending = []
        self.run(self.lines_of(name))

    def emit(self, kind, tok, size, file, line, text):
        it = Item(kind, tok, size, self.module, line, text)
        it.labels, self.pending = self.pending, []
        self.sections[self.sec].append(it)
        return it

    def run(self, lines):
        cond = []          # stack of [active, taken, parent_active]
        i = 0
        defining = None
        while i < len(lines):
            file, ln, raw = lines[i]
            i += 1
            if raw.startswith('*'):
                continue
            s = strip_comment(raw).rstrip()
            if not s.strip():
                continue
            label = None
            m = re.match(r'^([A-Za-z_$?][A-Za-z_0-9$?]*):?', s)
            rest = s
            if m and not s[0].isspace():
                label = m.group(1)
                rest = s[m.end():]
            parts = rest.strip().split(None, 1)
            op = parts[0] if parts else ''
            args = parts[1].strip() if len(parts) > 1 else ''
            up = op.upper()

            if defining is not None:
                if up == '.ENDM':
                    defining = None
                else:
                    defining['body'].append((file, ln, raw))
                continue
            active = all(c[0] for c in cond)
            if up == '.IF':
                cond.append([bool(self.value(args)) if active else False, False, active]); cond[-1][1] = cond[-1][0]
                continue
            if up == '.ELSEIF':
                c = cond[-1]
                c[0] = (not c[1]) and c[2] and bool(self.value(args)); c[1] = c[1] or c[0]
                continue
            if up == '.ELSE':
                c = cond[-1]
                c[0] = (not c[1]) and c[2]; c[1] = True
                continue
            if up == '.ENDIF':
                cond.pop()
                continue
            if not active:
                continue
            if up == '.MACRO':
                defining = {'params': [a for a in split_args(args) if a], 'body': []}
                self.macros[label.upper()] = defining
                continue
            if up in ('.SET', '.EQU', 'EQU', 'SET'):
                if label:
                    self.syms[label] = self.value(args)
                continue
            if label and up not in ('.USECT',):
                self.pending.append((label, file, ln))
            if not op:
                continue
            if op.startswith('||'):
                # second half of a parallel instruction: one word with the line before
                sec = self.sections[self.sec]
                if sec:
                    sec[-1].tok = '||'
                continue
            if up in self.macros:
                self.expand(self.macros[up], args, file, ln)
                continue
            if up.startswith('.'):
                self.directive(up, args, label, file, ln, raw)
                continue
            self.emit('I', canon(up), 1, file, ln, rest.strip())

    def expand(self, mac, args, file, ln):
        vals = split_args(args)
        self.uniq += 1
        tag = '_%d' % self.uniq
        params = mac['params']
        sub = {}
        for k, p in enumerate(params):
            v = vals[k] if k < len(vals) else ''
            if k == len(params) - 1 and len(vals) > len(params):
                v = ','.join(vals[k:])
            sub[p] = v
        body = mac['body']
        out = []
        j = 0
        while j < len(body):
            f, l, raw = body[j]
            t = raw.strip().upper()
            if t.startswith('.VAR'):
                j += 1
                continue
            if t.startswith('.LOOP'):
                # the one form used: .BREAK ($ISMEMBER(ITEM, LIST) == 0), then lines with ITEM
                k = j + 1
                blk = []
                var = lst = None
                while not body[k][2].strip().upper().startswith('.ENDLOOP'):
                    mm = re.search(r'\$ISMEMBER\(\s*(\w+)\s*,\s*(\w+)\s*\)', body[k][2])
                    if mm:
                        var, lst = mm.group(1), mm.group(2)
                    else:
                        blk.append(body[k])
                    k += 1
                items = split_args(sub.get(lst, '').strip('"')) if lst else []
                for itv in items:
                    for bf, bl, braw in blk:
                        out.append((file, ln, re.sub(r'\b%s\b' % re.escape(var), itv, braw)))
                j = k + 1
                continue
            out.append((file, ln, raw))
            j += 1
        res = []
        for f, l, raw in out:
            for p, v in sub.items():
                raw = raw.replace(':%s:' % p, v)
            for p, v in sub.items():
                raw = re.sub(r'(?<![A-Za-z_0-9$:])%s(?![A-Za-z_0-9$:])' % re.escape(p), lambda m: v, raw)
            raw = raw.replace('?', tag)
            res.append((f, l, raw))
        self.run(res)

    def directive(self, up, args, label, file, ln, raw):
        a = split_args(args)
        if up in ('.GLOBL', '.GLOBAL', '.DEF', '.REF', '.FILE', '.TITLE', '.PAGE', '.LIST', '.NOLIST', '.MLIST',
                  '.MNOLIST', '.OPTION', '.LENGTH', '.WIDTH', '.END', '.VERSION', '.SPACE0', '.NEWBLOCK', '.EMSG',
                  '.MMSG', '.WMSG', '.SSLIST', '.SSNOLIST', '.FCLIST', '.FCNOLIST', '.DRLIST', '.DRNOLIST', '.TAB',
                  '.ASG', '.EVAL', '.MEXIT', '.ENDM', '.VAR', '.SYMDEPTH', '.STAG', '.ETAG', '.MEMBER', '.EOS',
                  '.SYM', '.LINE', '.FUNC', '.ENDFUNC', '.BLOCK', '.ENDBLOCK', '.UTAG', '.EOU'):
            return
        if up in ('.INCLUDE', '.COPY'):
            name = args.strip().strip('"')
            keep = self.pending
            self.pending = []
            self.run(self.lines_of(name))
            self.pending = keep + self.pending
            return
        if up == '.TEXT':
            self.sec = '.text'; self.pending = []; return
        if up == '.DATA':
            self.sec = '.data'; self.pending = []; return
        if up == '.CONST':
            self.sec = '.const'; self.pending = []; return
        if up == '.SECT':
            self.sec = args.strip().strip('"'); self.pending = []; return
        if up == '.BSS':
            # the label was not taken as one: ".bss NAME,size" has it as its first operand
            self.bss.append(('.bss', a[0], self.value(a[1]) if len(a) > 1 else 1, self.module, ln))
            return
        if up == '.USECT':
            self.bss.append((a[0].strip('"'), label, self.value(a[1]) if len(a) > 1 else 1, self.module, ln))
            return
        if up in ('.WORD', '.INT', '.LONG', '.FLOAT', '.FIELD', '.BYTE', '.HWORD', '.SFLOAT', '.IEEE', '.QXX'):
            first = True
            for x in (a or ['0']):
                it = self.emit('D', up, 1, file, ln, x)
                first = False
            return
        if up in ('.STRING',):
            n = 0
            for x in a:
                x = x.strip()
                n += len(x) - 2 if x.startswith('"') else 1
            self.emit('D', up, max(n, 0), file, ln, args)
            return
        if up == '.SPACE':
            self.emit('D', up, self.value(a[0]), file, ln, args)
            return
        if up == '.ALIGN':
            self.emit('A', up, 0, file, ln, args)
            return
        self.unknown['<directive> ' + up] += 1


def load_dis(path):
    words, toks = [], []
    for l in open(path, encoding='latin-1'):
        words.append(int(l[7:15], 16))
        t = l[17:].split()
        mn = t[0] if t else ''
        m = re.match(r'^(CALL|B|DB|RETS|RETI|TRAP)([A-Z]+?)(\$[0-9A-F]+|[A-Z]+[0-9]+)?$', mn)
        if '$' in mn:
            mn = mn[:mn.index('$')]
        toks.append(canon(mn))
    return words, toks


def make_index(toks, k=10):
    idx = collections.defaultdict(list)
    for p in range(len(toks) - k):
        idx[tuple(toks[p:p + k])].append(p)
    return idx


def walk(items, toks, start, index, look=400, need=10, window=12, k=10):
    """lay the items onto the ROM from 'start'; returns (matched, mismatched, list of gaps)"""
    pos = start
    n = len(items)
    i = 0
    ok = bad = 0
    gaps = []

    def anchor(si):
        # the next run of k instructions without data between them that the ROM has exactly once
        j = si
        while j + k <= n:
            run = items[j:j + k]
            if all(x.kind == 'I' and x.tok != '||' for x in run):
                hits = index.get(tuple(x.tok for x in run), ())
                if len(hits) == 1:
                    return j, hits[0]
            j += 1
        return None, None

    def agree(si, rp):
        good = cnt = 0
        k = si
        p = rp
        while k < n and cnt < window:
            it = items[k]
            if it.kind == 'I':
                if it.tok != '||':
                    cnt += 1
                    if p < len(toks) and toks[p] == it.tok:
                        good += 1
                p += 1
            elif it.kind == 'A':
                p = (p + 31) & ~31
            else:
                p += it.size
            k += 1
        return good, cnt

    while i < n:
        it = items[i]
        if pos is None:
            j, hit = anchor(i)
            if hit is None:
                gaps.append((it.file, it.line, 0, 'not found in the ROM from here to the end of the module'))
                return ok, bad + sum(1 for x in items[i:] if x.kind == 'I'), gaps, None
            # what lies in front of the place found (a module usually begins with tables): lay it out backwards
            back, q = hit, j
            while q > i:
                x = items[q - 1]
                if x.kind == 'A' or back - x.size < 0x40:
                    break
                if x.kind == 'I' and x.tok != '||' and toks[back - 1] != x.tok:
                    break
                back -= x.size
                x.addr = back
                if x.kind == 'I':
                    ok += 1
                q -= 1
            if q > i:
                gaps.append((it.file, it.line, hit, 'skipped %d source lines to find the ROM again' % (q - i)))
                bad += sum(1 for x in items[i:q] if x.kind == 'I')
            i, pos = j, hit
            continue
        if it.kind == 'A':
            it.addr = pos
            pos = (pos + 31) & ~31
            i += 1
            continue
        if it.kind == 'D' or it.tok == '||' or (pos < len(toks) and toks[pos] == it.tok):
            it.addr = pos
            pos += it.size
            if it.kind == 'I':
                ok += 1
            i += 1
            continue
        # disagreement: is it a single different instruction, or is something inserted / missing?
        g, c = agree(i + 1, pos + 1)
        if c and g >= c - 1:
            it.addr = pos; pos += 1; i += 1; bad += 1
            gaps.append((it.file, it.line, pos - 1, 'different instruction: %s / ROM %s' % (it.tok, toks[pos - 1])))
            continue
        best = None
        for d in range(1, look):
            for ds, dr in ((0, d), (d, 0)):
                if i + ds >= n:
                    continue
                skipw = sum(x.size for x in items[i:i + ds])
                g, c = agree(i + ds, pos + dr)
                if c >= min(window, 4) and g >= min(need, c) and (best is None or g > best[0]):
                    best = (g, ds, dr)
            if best:
                break
        if not best:
            for d1 in range(1, 120):
                for d2 in range(1, 120):
                    g, c = agree(i + d1, pos + d2)
                    if c >= window and g >= need:
                        best = (g, d1, d2); break
                if best:
                    break
        if not best:
            pos = None
            continue
        g, ds, dr = best
        gaps.append((it.file, it.line, pos, 'source has %d lines the ROM has not, ROM has %d words the source has not' % (ds, dr)))
        bad += sum(1 for x in items[i:i + ds] if x.kind == 'I')
        i += ds
        pos += dr
    return ok, bad, gaps, pos


def main():
    srcdir, dis = sys.argv[1], sys.argv[2]
    out = sys.argv[3] if len(sys.argv) > 3 else None
    a = Asm(srcdir)
    order = []
    for l in open(os.path.join(srcdir, a.names['CUSA.CMD']), encoding='latin-1'):
        l = re.sub(r'/\*.*?\*/', '', l)
        m = re.match(r'^\s*e:(\w+)\.obj', l)
        if m:
            order.append(m.group(1).upper() + '.ASM')
    for f in order:
        a.module_file(f)
    words, toks = load_dis(dis)
    index = make_index(toks)
    print('modules', len(order), ' macros', len(a.macros), ' symbols', len(a.syms))
    for s, items in a.sections.items():
        print('section %-10s %6d items  %6d words  %6d instructions' % (
            s, len(items), sum(x.size for x in items), sum(1 for x in items if x.kind == 'I')))
    if a.unknown:
        print('not understood:', a.unknown.most_common(40))
    syms = []
    for sec, start in (('.text', 0x40), ('THECODE', 0x10000)):
        items = a.sections.get(sec, [])
        ok = bad = 0
        gaps = []
        mods = collections.OrderedDict()
        for it in items:
            mods.setdefault(it.file, []).append(it)
        pos = start
        for f, its in mods.items():
            o, b, g, pos = walk(its, toks, None, index)
            ok += o; bad += b; gaps += g
        print('\n%s: %d instructions agree, %d do not' % (sec, ok, bad))
        per = collections.OrderedDict()
        for it in items:
            p = per.setdefault(it.file, [0, 0, None, None])
            if it.kind == 'I':
                p[0 if it.addr is not None else 1] += 1
            if it.addr is not None:
                p[2] = it.addr if p[2] is None else p[2]
                p[3] = it.addr
        for f, (m, u, lo, hi) in per.items():
            print('  %-14s %05X-%05X  placed %5d  not placed %4d' % (f, lo or 0, hi or 0, m, u))
        print('  differences: %d' % len(gaps))
        for g in gaps[:400]:
            print('    %-12s line %5d  at %05X  %s' % g)
        for it in items:
            if it.addr is not None:
                for lab, f, ln in it.labels:
                    syms.append((it.addr, lab, 'code' if it.kind == 'I' else 'data', it.file, ln))
    # how much of the ROM's program the source accounts for
    used = collections.Counter()
    for sec in ('.text', 'THECODE'):
        for it in a.sections.get(sec, []):
            if it.addr is not None:
                for k in range(max(it.size, 0)):
                    used[it.addr + k] += 1
    twice = sum(1 for v in used.values() if v > 1)
    lo, hi = 0x40, max(x for x in used if x < 0x10000)
    holes, run = [], None
    for x in range(lo, hi + 1):
        if x not in used:
            run = [x, x] if run is None else [run[0], x]
        elif run:
            holes.append(run); run = None
    print()
    print('program RAM image %05X-%05X: %d words, %d of them named by the source, %d claimed twice' % (
        lo, hi, hi - lo + 1, sum(1 for x in used if lo <= x <= hi), twice))
    print('  not named: %d words in %d places; the largest:' % (sum(b - a_ + 1 for a_, b in holes), len(holes)))
    for a_, b in sorted(holes, key=lambda h: h[0] - h[1])[:25]:
        print('    %05X-%05X  %5d words' % (a_, b, b - a_ + 1))
    if out:
        with open(out, 'w') as f:
            for s in sorted(syms):
                f.write('%05X %s %s %s %d\n' % s)
        print('\n%d labels written to %s' % (len(syms), out))


if __name__ == '__main__':
    main()
