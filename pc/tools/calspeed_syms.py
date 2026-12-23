# calspeed_syms.py <raw disk image> [number of the program] [> names.txt]
#
# California Speed's hard disk holds the game's program as ELF files that still carry their symbol table: the names of
# 1,740 functions and 738 variables with their addresses (found 23 December 2026; the 2.1a program in RAM is that file's
# code to the word). This lists them. The image is the disk as plain sectors, made from the user's own CHD with MAME's
#   chdman extracthd -i calspeed.chd -o calspeed.img        (4.3 GB; into a scratch folder, never into MAME's)
# Without a number: the programs found (a sector that starts with 7F "ELF"), their code size and what they name.
# With a number: that program's table, one "address kind name" a line (F function, D data, - neither), by address.
# Only global names are in the table: the program's static functions have none (one stretch of 107 KB is without).
# Cruis'n Exotica has nothing like it: its program ROMs are a bare image, searched the same day.
import sys, mmap, struct

def programs(m):
    at = m.find(b'\x7fELF')
    while at >= 0:
        if at % 512 == 0 and m[at + 4] == 1 and m[at + 5] == 1:
            yield at
        at = m.find(b'\x7fELF', at + 1)

def read(m, base):
    shoff = struct.unpack('<I', m[base + 32:base + 36])[0]
    shentsize, shnum, _ = struct.unpack('<HHH', m[base + 46:base + 52])
    secs = [struct.unpack('<10I', m[base + shoff + i * shentsize:base + shoff + i * shentsize + 40]) for i in range(shnum)]
    text = [s for s in secs if s[1] == 1]
    symtab = [s for s in secs if s[1] == 2]
    names = []
    if symtab:
        s = symtab[0]
        strings = base + secs[s[6]][4]
        for i in range(s[5] // 16):
            name, value, _, info, _, _ = struct.unpack('<IIIBBH', m[base + s[4] + i * 16:base + s[4] + i * 16 + 16])
            kind = info & 15
            if name and kind in (0, 1, 2):
                a = strings + name
                names.append((value, 'F' if kind == 2 else 'D' if kind == 1 else '-', m[a:m.find(b'\0', a, a + 256)].decode('latin1')))
    return (text[0][5] if text else 0), sorted(names)

def main():
    if len(sys.argv) < 2:
        print(__doc__ or 'calspeed_syms.py <raw disk image> [number of the program]')
        return 1
    with open(sys.argv[1], 'rb') as f:
        m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        found = list(programs(m))
        if len(sys.argv) < 3:
            for n, base in enumerate(found):
                code, names = read(m, base)
                print('%d: at %X, code %X bytes, %d functions, %d variables' % (n, base, code, sum(1 for x in names if x[1] == 'F'), sum(1 for x in names if x[1] == 'D')))
            if not found:
                print('no program found')
            return 0
        code, names = read(m, found[int(sys.argv[2])])
        for value, kind, name in names:
            print('%08X %s %s' % (value, kind, name))
    return 0

if __name__ == '__main__':
    sys.exit(main())
