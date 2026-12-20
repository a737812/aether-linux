#!/usr/bin/env python3
"""java2a.py — translate a Java .class subset (integer arithmetic, locals, static
methods, branches, System.out.println/print of int/String) to Aether-C (.a) that
abcc compiles to AetherRT bytecode (.abc). Usage: java2a.py Foo.class -o foo.a"""
import sys, struct

class CP:
    def __init__(self, b):
        self.b = b; self.n = struct.unpack('>H', b[8:10])[0]; self.e = [None] * self.n
        i = 10; k = 1
        while k < self.n:
            tag = b[i]; i += 1
            if tag == 1:
                l = struct.unpack('>H', b[i:i+2])[0]; i += 2
                self.e[k] = ('utf8', b[i:i+l].decode('utf-8', 'replace')); i += l
            elif tag in (3, 4):
                self.e[k] = ('int' if tag == 3 else 'float', struct.unpack('>i', b[i:i+4])[0] if tag == 3 else struct.unpack('>f', b[i:i+4])[0]); i += 4
            elif tag in (5, 6):
                self.e[k] = ('long' if tag == 5 else 'double', 0); i += 8; k += 1
            elif tag in (7, 8, 16, 19, 20):
                self.e[k] = ({7: 'class', 8: 'string', 16: 'mtype', 19: 'module', 20: 'package'}[tag], struct.unpack('>H', b[i:i+2])[0]); i += 2
            elif tag in (9, 10, 11, 12, 17, 18):
                self.e[k] = ({9: 'field', 10: 'method', 11: 'imethod', 12: 'nat', 17: 'dyn', 18: 'indy'}[tag],
                             struct.unpack('>HH', b[i:i+4])); i += 4
            elif tag == 15:
                self.e[k] = ('mhandle', struct.unpack('>BH', b[i:i+3])); i += 3
            else:
                raise SystemExit('unknown cp tag %d' % tag)
            k += 1
    def utf8(self, k): return self.e[k][1] if self.e[k] and self.e[k][0] == 'utf8' else ''
    def cls(self, k): return self.utf8(self.e[k][1])
    def nat(self, k): a, b = self.e[k][1]; return self.utf8(a), self.utf8(b)
    def member(self, k):
        c, nt = self.e[k][1]; return self.cls(c), self.nat(nt)

def parse_class(b):
    cp = CP(b)
    i = 10 - 2
    # after constant pool: access_flags, this, super, interfaces
    i = 10; k = 1
    while k < cp.n:
        tag = b[i]; i += 1
        if tag == 1:
            l = struct.unpack('>H', b[i:i+2])[0]; i += 2 + l
        elif tag in (3, 4, 9, 10, 11, 12, 17, 18): i += 4
        elif tag in (5, 6): i += 8; k += 1
        elif tag in (7, 8, 16, 19, 20): i += 2
        elif tag == 15: i += 3
        k += 1
    i += 6
    ni = struct.unpack('>H', b[i:i+2])[0]; i += 2 + 2 * ni
    nf = struct.unpack('>H', b[i:i+2])[0]; i += 2
    for _ in range(nf):
        i += 6
        na = struct.unpack('>H', b[i:i+2])[0]; i += 2
        for _ in range(na):
            al = struct.unpack('>I', b[i+2:i+6])[0]; i += 6 + al
    nm = struct.unpack('>H', b[i:i+2])[0]; i += 2
    methods = []
    for _ in range(nm):
        acc, nidx, didx, na = struct.unpack('>HHHH', b[i:i+8]); i += 8
        code = None; mloc = 0
        for _ in range(na):
            an = cp.utf8(struct.unpack('>H', b[i:i+2])[0]); al = struct.unpack('>I', b[i+2:i+6])[0]; i += 6
            body = b[i:i+al]; i += al
            if an == 'Code':
                ms, mloc, cl = struct.unpack('>HHI', body[:8])
                code = body[8:8+cl]
        methods.append({'acc': acc, 'name': cp.utf8(nidx), 'desc': cp.utf8(didx), 'code': code, 'max_locals': mloc})
    return cp, methods

def parse_desc(d):
    assert d[0] == '('
    i = 1; ps = []
    while d[i] != ')':
        t = d[i]; assert t in 'IZB', 'unsupported param type ' + t
        ps.append(t); i += 1
    r = d[i+1]
    assert r in 'VIZB', 'unsupported return type ' + r
    return ps, r

def bytecode_len(b, j):
    op = b[j]
    if 0x99 <= op <= 0xa4 or op in (0xa7, 0xc6, 0xc7): return 3
    if op == 0x84: return 3
    if op in (0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xbb, 0xbd, 0xc0, 0xc1, 0x13, 0x14): return 3
    if op == 0xb9: return 5
    if op == 0x12 or op in (0x15, 0x16, 0x17, 0x18, 0x19, 0x36, 0x37, 0x38, 0x39, 0x3a, 0xa9): return 2
    return 1

def translate_method(cp, name, desc, code, max_locals, methods_index):
    ps, ret = parse_desc(desc)
    b = code; end = len(b); locals_n = max(max_locals, len(ps))
    # pass 1: block leaders (targets + instruction after branch/return) and successors
    targets = {0}; succ = {}
    j = 0
    while j < end:
        op = b[j]; ln = bytecode_len(b, j); nxt = j + ln
        if 0x99 <= op <= 0xa4 or op in (0xa7, 0xc6, 0xc7):
            off = struct.unpack('>h', b[j+1:j+3])[0]; targets.add(j + off); targets.add(nxt)
        elif op in (0xac, 0xad, 0xae, 0xb0, 0xb1, 0xbf):
            targets.add(nxt)
        j = nxt
    leaders = sorted(x for x in targets if x < end)
    leader_set = set(leaders)
    blocks = []   # (offset, [stmts])
    stmts = []; stack = []; ntemp = [0]
    def tmp():
        t = 't%d' % ntemp[0]; ntemp[0] += 1; return t
    def push(v, t='I'): stack.append((v, t))
    def pop(): return stack.pop()
    def flush_block(next_off):
        stmts.append('pc = %d; continue;' % next_off)
        blocks.append((cur[0], list(stmts))); stmts.clear()
    cur = [None]
    i = 0
    while i < end:
        if i in leader_set:
            if cur[0] is not None:
                stmts.append('pc = %d; continue;' % i)
                blocks.append((cur[0], list(stmts))); stmts.clear()
            cur[0] = i
        op = b[i]; ln = bytecode_len(b, i); i += 1
        if op == 0x02: push('-1')
        elif 0x03 <= op <= 0x08: push(str(op - 0x03))
        elif op == 0x10: push(str(struct.unpack('>b', b[i:i+1])[0])); i += 1
        elif op == 0x11: push(str(struct.unpack('>h', b[i:i+2])[0])); i += 2
        elif op in (0x12, 0x13):
            if op == 0x12: k = b[i]; i += 1
            else: k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            e = cp.e[k]
            if e[0] == 'string': push('"' + cp.utf8(e[1]).replace('\\', '\\\\').replace('"', '\\"') + '"', 'S')
            elif e[0] == 'int': push(str(e[1]))
            else: raise SystemExit('ldc unsupported %s' % e[0])
        elif 0x1a <= op <= 0x1d: push('l%d' % (op - 0x1a))
        elif op == 0x15: push('l%d' % b[i]); i += 1
        elif 0x3b <= op <= 0x3e:
            v, t = pop(); stmts.append('l%d = %s;' % (op - 0x3b, v))
        elif op == 0x36:
            v, t = pop(); stmts.append('l%d = %s;' % (b[i], v)); i += 1
        elif op == 0x84:
            idx, inc = b[i], struct.unpack('>b', b[i+1:i+2])[0]; i += 2
            stmts.append('l%d = l%d + %d;' % (idx, idx, inc))
        elif op in (0x60, 0x64, 0x68, 0x6c, 0x70):
            bv, bt = pop(); av, at = pop(); t = tmp()
            o = {0x60: '+', 0x64: '-', 0x68: '*', 0x6c: '/', 0x70: '%'}[op]
            stmts.append('%s = %s %s %s;' % (t, av, o, bv)); push(t)
        elif op == 0x57: pop()
        elif op == 0x59:
            v, t = pop(); push(v, t); push(v, t)
        elif (0x99 <= op <= 0x9e) or (0x9f <= op <= 0xa4) or op in (0xc6, 0xc7):
            off = struct.unpack('>h', b[i:i+2])[0]; i += 2
            tgt = (i - 3) + off
            cmp2 = {0x9f: '==', 0xa0: '!=', 0xa1: '<', 0xa2: '>=', 0xa3: '>', 0xa4: '<=', 0xc6: '==', 0xc7: '!='}
            cmp1 = {0x99: '==', 0x9a: '!=', 0x9b: '<', 0x9c: '>=', 0x9d: '>', 0x9e: '<='}
            if op in (0xc6, 0xc7):
                av, at = pop()
                stmts.append('if (%s %s 0) { pc = %d; continue; }' % (av, cmp2[op], tgt))
            elif op <= 0x9e:
                av, at = pop()
                stmts.append('if (%s %s 0) { pc = %d; continue; }' % (av, cmp1[op], tgt))
            else:
                bv, bt = pop(); av, at = pop()
                stmts.append('if (%s %s %s) { pc = %d; continue; }' % (av, cmp2[op], bv, tgt))
        elif op == 0xa7:
            off = struct.unpack('>h', b[i:i+2])[0]; i += 2
            stmts.append('pc = %d; continue;' % ((i - 3) + off))
        elif op == 0xb2:
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            if c == 'java/lang/System' and nm == 'out': push('0', 'OUT')
            else: raise SystemExit('unsupported getstatic %s.%s' % (c, nm))
        elif op == 0xb6:
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            if c == 'java/io/PrintStream' and nm in ('println', 'print'):
                v, t = pop(); rec, rt = pop()
                if t == 'S':
                    stmts.append('print(%s);' % v)
                else:
                    stmts.append('print(to_str(%s));' % v)
                pass  # AetherRT print() already ends the line
            else: raise SystemExit('unsupported invokevirtual %s.%s' % (c, nm))
        elif op == 0xb8:
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            ps2, r2 = parse_desc(d)
            args = [pop()[0] for _ in ps2][::-1]
            if r2 == 'V':
                stmts.append('%s(%s);' % (mangle(nm, d), ', '.join(args)))
            else:
                t = tmp(); stmts.append('%s = %s(%s);' % (t, mangle(nm, d), ', '.join(args))); push(t)
        elif op in (0xac, 0xad, 0xae, 0xb0):
            v, t = pop(); stmts.append('return %s;' % v); stmts.append('pc = -1; continue;')
        elif op == 0xb1:
            stmts.append('return 0;')
        elif op == 0x00: pass
        else:
            raise SystemExit('unsupported java opcode 0x%02x at %d in %s' % (op, i - 1, name))
        # jump to byte length used
        i = i  # already advanced
    if cur[0] is not None and stmts:
        blocks.append((cur[0], list(stmts)))
    temps = ['t%d' % j for j in range(ntemp[0])]
    out = []
    args = ', '.join('int l%d' % j for j in range(len(ps)))
    out.append('int %s(%s) {' % (mangle(name, desc), args))
    extra = ['l%d = 0' % j for j in range(len(ps), locals_n)]
    decl = extra + temps + ['pc = 0']
    out.append('  int ' + ', '.join(decl) + ';')
    out.append('  while (pc >= 0) {')
    first = True
    for off, st in blocks:
        kw = 'if' if first else 'else if'
        first = False
        out.append('  %s (pc == %d) {' % (kw, off))
        out.extend('    ' + x for x in st)
        out.append('  }')
    out.append('  }')
    out.append('  return 0;')
    out.append('}')
    return out

def mangle(name, desc):
    ps, r = parse_desc(desc)
    return 'j_' + name + '_' + ''.join(ps) + r

def main():
    a = sys.argv[1:]
    if len(a) < 3 or a[1] != '-o':
        print(__doc__); sys.exit(2)
    b = open(a[0], 'rb').read()
    assert b[:4] == b'\xca\xfe\xba\xbe', 'not a .class file'
    cp, methods = parse_class(b)
    out = ['/* translated from %s by java2a.py */' % a[0]]
    for m in methods:
        if m['code'] is None: continue
        if not (m['acc'] & 0x0008): continue  # static only
        if m['name'] == 'main':
            # special-case public static void main(String[]): no supported args
            m2 = dict(m); m2['desc'] = '()V'; m2['code'] = m['code']
            out.extend(translate_method(cp, 'main', '()V', m['code'], m['max_locals'], None))
            continue
        try:
            out.extend(translate_method(cp, m['name'], m['desc'], m['code'], m['max_locals'], None))
        except SystemExit as e:
            if 'main' in m['name']: raise
            print('java2a: skipped %s (%s)' % (m['name'], e), file=sys.stderr)
    out.append('int main() {')
    out.append('  j_main_V();')
    out.append('  return 0;')
    out.append('}')
    open(a[2], 'w').write('\n'.join(out) + '\n')
    print('java2a: translated -> %s' % a[2])

main()
