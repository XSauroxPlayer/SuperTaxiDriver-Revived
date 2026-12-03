"""Dump the object tree of binary DirectX .x files (xof 0303bin 0032).
Usage: python tools/xdump.py file.x [-v]     or     python tools/xdump.py --stats <dir>"""
import struct, sys, pathlib, collections

def tokens(d):
    p = 16
    while p + 2 <= len(d):
        t = struct.unpack_from('<H', d, p)[0]; p += 2
        if t == 1:
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            yield ('name', d[p:p + n].decode('latin1')); p += n
        elif t == 2:
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            s = d[p:p + n].decode('latin1'); p += n + 2
            yield ('str', s)
        elif t == 3:
            yield ('ints', [struct.unpack_from('<I', d, p)[0]]); p += 4
        elif t == 5:
            yield ('guid', d[p:p + 16]); p += 16
        elif t == 6:
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            yield ('ints', list(struct.unpack_from('<%dI' % n, d, p))); p += 4 * n
        elif t == 7:
            n = struct.unpack_from('<I', d, p)[0]; p += 4
            yield ('floats', list(struct.unpack_from('<%df' % n, d, p))); p += 4 * n
        else:
            yield ('tok', t)

def objects(d):
    """Yields (depth, template, name, values) for each data object."""
    stack = []; pend = []
    for k, v in tokens(d):
        if k == 'name': pend.append(v)
        elif k == 'tok' and v == 0x0a:
            stack.append([pend[0] if pend else '?', pend[1] if len(pend) > 1 else '', []]); pend = []
        elif k == 'tok' and v == 0x0b:
            o = stack.pop(); yield len(stack), o[0], o[1], o[2]
        elif k in ('ints', 'floats', 'str'):
            if stack: stack[-1][2].append((k, v))
        elif k == 'tok' and v == 0x1f:
            pass

if sys.argv[1] == '--stats':
    c = collections.Counter(); hdr = collections.Counter()
    for f in pathlib.Path(sys.argv[2]).rglob('*'):
        if f.suffix.lower() != '.x': continue
        d = f.read_bytes(); hdr[d[:16]] += 1
        for depth, t, n, vals in objects(d): c[(depth, t)] += 1
    print(hdr); [print(k, v) for k, v in sorted(c.items())]
else:
    d = pathlib.Path(sys.argv[1]).read_bytes()
    for depth, t, n, vals in objects(d):
        summ = ' '.join('%s[%d]' % (k, len(v)) if k != 'str' else repr(v) for k, v in vals)
        print('  ' * depth + t, n, summ[:200])
        if '-v' in sys.argv: print('  ' * depth, vals)
