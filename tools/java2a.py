#!/usr/bin/env python3
"""java2a.py — translate a Java .class subset to Aether-C (.a) for `abcc` -> AetherRT
bytecode (.abc).

Supported: int/long arithmetic & bitwise ops, float/double via 1e-6 fixed point
helpers, locals, branches, loops, static methods, System.out.print/println of
int/float/String, String methods (length/equals/concat/toString), StringBuilder
(new/append/toString), invokedynamic string concatenation
(makeConcat/makeConcatWithConstants), and simple classes with numeric fields
(new/dup/constructors/getfield/putfield/invokevirtual/own static fields).
Not supported (clear error): arrays, exceptions, interfaces, float literals' exact
IEEE semantics (fixed-point approximation), String-typed object fields.
Usage: java2a.py Foo.class -o foo.a"""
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
            elif tag == 3:
                self.e[k] = ('int', struct.unpack('>i', b[i:i+4])[0]); i += 4
            elif tag == 4:
                self.e[k] = ('float', struct.unpack('>f', b[i:i+4])[0]); i += 4
            elif tag == 5:
                self.e[k] = ('long', struct.unpack('>q', b[i:i+8])[0]); i += 8; k += 1
            elif tag == 6:
                self.e[k] = ('double', struct.unpack('>d', b[i:i+8])[0]); i += 8; k += 1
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
    def utf8(self, k):
        e = self.e[k]
        if e and e[0] == 'utf8': return e[1]
        if e and e[0] == 'string': return self.utf8(e[1])
        return ''
    def cls(self, k): return self.utf8(self.e[k][1])
    def nat(self, k): a, b = self.e[k][1]; return self.utf8(a), self.utf8(b)
    def member(self, k):
        c, nt = self.e[k][1]; return self.cls(c), self.nat(nt)

def read_attrs(cp, b, i, total=None):
    na = struct.unpack('>H', b[i:i+2])[0]; i += 2
    attrs = []
    for _ in range(na):
        nidx = struct.unpack('>H', b[i:i+2])[0]; al = struct.unpack('>I', b[i+2:i+6])[0]; i += 6
        attrs.append((cp.utf8(nidx), b[i:i+al])); i += al
    return attrs, i

def parse_class(b):
    cp = CP(b)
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
    acc, this_c, super_c = struct.unpack('>HHH', b[i:i+6]); i += 6
    cname = cp.cls(this_c)
    ni = struct.unpack('>H', b[i:i+2])[0]; i += 2 + 2 * ni
    # fields
    nf = struct.unpack('>H', b[i:i+2])[0]; i += 2
    fields = []
    for _ in range(nf):
        facc, fn, fd = struct.unpack('>HHH', b[i:i+6]); i += 6
        attrs, i = read_attrs(cp, b, i)
        fields.append({'acc': facc, 'name': cp.utf8(fn), 'desc': cp.utf8(fd), 'static': bool(facc & 0x0008)})
    # methods
    nm = struct.unpack('>H', b[i:i+2])[0]; i += 2
    methods = []
    for _ in range(nm):
        macc, nidx, didx = struct.unpack('>HHH', b[i:i+6]); i += 6
        attrs, i = read_attrs(cp, b, i)
        code = None; mloc = 0
        for an, body in attrs:
            if an == 'Code':
                ms, mloc, cl = struct.unpack('>HHI', body[:8])
                code = body[8:8+cl]
        methods.append({'acc': macc, 'name': cp.utf8(nidx), 'desc': cp.utf8(didx),
                        'code': code, 'max_locals': mloc, 'static': bool(macc & 0x0008)})
    # class attributes (BootstrapMethods)
    cattrs, i = read_attrs(cp, b, i)
    bootstrap = []
    for an, body in cattrs:
        if an == 'BootstrapMethods':
            cnt = struct.unpack('>H', body[:2])[0]; j = 2
            for _ in range(cnt):
                mh, na = struct.unpack('>HH', body[j:j+4]); j += 4
                args = []
                for _ in range(na):
                    args.append(struct.unpack('>H', body[j:j+2])[0]); j += 2
                bootstrap.append((mh, args))
    return cp, methods, {'name': cname, 'super': cp.cls(super_c) if super_c else '', 'fields': fields, 'bootstrap': bootstrap}

def parse_type(d, i):
    t = d[i]
    if t in 'IZBCSFJDV': return d[i], i + 1
    if t == 'L':
        j = d.index(';', i)
        return d[i:j+1], j + 1
    if t == '[':
        j = i
        while d[j] == '[': j += 1
        if d[j] == 'L':
            j = d.index(';', j)
        return d[i:j+1], j + 1
    raise SystemExit('bad type descriptor char %r in %s' % (t, d))

def parse_raw_desc(d):
    assert d[0] == '('
    i = 1; ps = []
    while d[i] != ')':
        t, i = parse_type(d, i); ps.append(t)
    t, i = parse_type(d, i + 1) if i + 1 < len(d) else ('V', i + 1)
    return ps, t

def norm(t):
    if t in ('I', 'Z', 'B', 'C', 'S'): return 'I'
    if t == 'J': return 'J'
    if t in ('F', 'D'): return 'F'
    if t[0] == '[': return 'A'
    if t == 'Ljava/lang/String;': return 'S'
    if t == 'V': return 'V'
    return 'O'

def parse_desc(d):
    ps, r = parse_raw_desc(d)
    return [norm(x) for x in ps], norm(r)

def mangle(name, desc):
    ps, r = parse_desc(desc)
    return 'j_' + name.replace('<', '_').replace('>', '_') + '_' + ''.join(ps) + '_' + r

def jtype(t):
    return 'string' if t in ('S', 'SB') else 'int'

PRELUDE = r"""
int jf_from_int(int a) { return a * 1000000; }
int jf_to_int(int a) { if (a >= 0) { return a / 1000000; } return -((-a) / 1000000); }
int jf_mul(int a, int b) { return (a * b) / 1000000; }
int jf_div(int a, int b) { if (b == 0) { return 0; } return (a * 1000000) / b; }
int jf_rem(int a, int b) { if (b == 0) { return 0; } return a % b; }
string jf_fmt(int v) {
  int neg = 0;
  if (v < 0) { neg = 1; v = -v; }
  int ip = v / 1000000;
  int rem = v % 1000000;
  string sign = "";
  if (neg) { sign = "-"; }
  if (rem == 0) { return sign + to_str(ip) + ".0"; }
  int scale = 100000;
  while (scale > 1 && (rem % 10) == 0) { rem = rem / 10; scale = scale / 10; }
  string f = "";
  while (scale > 0) { int q = rem / scale; rem = rem % scale; f = f + to_str(q); scale = scale / 10; }
  return sign + to_str(ip) + "." + f;
}
int jf_print(int v) { print(jf_fmt(v)); return 0; }
int jf_cmp(int a, int b) { if (a > b) { return 1; } if (a < b) { return -1; } return 0; }
int jf_ushr32(int a, int b) { return (a & 4294967295) >> (b & 31); }
int jf_i2b(int x) { x = x & 255; if (x >= 128) { x = x - 256; } return x; }
int jf_i2s(int x) { x = x & 65535; if (x >= 32768) { x = x - 65536; } return x; }
int jf_i2c(int x) { return x & 65535; }
"""

def translate_method(cp, info, m, all_methods, obj_counter):
    name, desc, code, max_locals = m['name'], m['desc'], m['code'], m['max_locals']
    ps_raw, ret_raw = parse_raw_desc(desc)
    ps = [norm(x) for x in ps_raw]
    ret = norm(ret_raw)
    is_static = m['static']
    if name == 'main':
        ps = []; ret = 'V'; is_static = True; desc_key = '()V'
    else:
        desc_key = desc
    b = code; end = len(b)
    slot_types = {}
    param_slots = []   # list of (jvm_slot, type)
    slot = 0
    if not is_static:
        param_slots.append((0, 'I')); slot = 1
    for raw, t in zip(ps_raw, ps):
        param_slots.append((slot, t)); slot_types[slot] = t
        slot += 2 if raw in ('J', 'D') else 1
    locals_n = max(max_locals, slot)
    # leaders
    def blen(j):
        op = b[j]
        if op == 0x12: return 2
        if op in (0x13, 0x14, 0x84): return 3
        if op in (0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xbb, 0xbd, 0xc0, 0xc1): return 3
        if op in (0xb9, 0xba): return 5
        if op == 0xbc: return 2
        if 0x99 <= op <= 0xa8 or op in (0xc6, 0xc7): return 3
        if op in (0x15, 0x16, 0x17, 0x18, 0x19, 0x36, 0x37, 0x38, 0x39, 0x3a): return 2
        return 1
    targets = {0}
    j = 0
    while j < end:
        op = b[j]; ln = blen(j); nxt = j + ln
        if 0x99 <= op <= 0xa8 or op in (0xc6, 0xc7):
            off = struct.unpack('>h', b[j+1:j+3])[0]; targets.add(j + off); targets.add(nxt)
        elif op in (0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xbf):
            targets.add(nxt)
        j = nxt
    leaders = sorted(x for x in targets if x < end)
    leader_set = set(leaders)
    blocks = []
    stmts = []
    stack = []
    temps = {}    # name -> type
    temp_order = []
    obj_decls = []  # (name, size)
    def tmp(t='I'):
        nm = 't%d' % len(temp_order)
        temp_order.append(nm); temps[nm] = t
        return nm
    def push(v, t='I'): stack.append((v, t))
    def pop(): return stack.pop()
    def vstr(v, t):
        if t == 'S': return v
        if t == 'F': return 'jf_fmt(%s)' % v
        return 'to_str(%s)' % v
    def esc(s):
        return '"' + s.replace('\\', '\\\\').replace('"', '\\"').replace('\n', '\\n').replace('\t', '\\t') + '"'
    def flush_block(next_off):
        stmts.append('pc = %d; continue;' % next_off)
        blocks.append((cur[0], list(stmts))); stmts.clear()
    cur = [None]
    def field_slot(nm, fd):
        idx = 1
        for f in info['fields']:
            if f['static']: continue
            if f['name'] == nm and f['desc'] == fd: return idx
            idx += 1
        return None
    i = 0
    while i < end:
        if i in leader_set:
            if cur[0] is not None:
                stmts.append('pc = %d; continue;' % i)
                blocks.append((cur[0], list(stmts))); stmts.clear()
            cur[0] = i
        op = b[i]; ln = blen(i); i += 1
        if op == 0x00: pass
        elif op == 0x01: push('0')            # aconst_null
        elif op == 0x02: push('-1')
        elif 0x03 <= op <= 0x08: push(str(op - 0x03))
        elif op == 0x09: push('0', 'I'); 
        elif op == 0x0a: push('1', 'I')
        elif op in (0x0b, 0x0c, 0x0d):
            push(str(round((op - 0x0b) * 1000000)), 'F')
        elif op in (0x0e, 0x0f):
            push(str((op - 0x0e) * 1000000), 'F')
        elif op == 0x10: push(str(struct.unpack('>b', b[i:i+1])[0])); i += 1
        elif op == 0x11: push(str(struct.unpack('>h', b[i:i+2])[0])); i += 2
        elif op in (0x12, 0x13, 0x14):
            if op == 0x12: k = b[i]; i += 1
            else: k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            e = cp.e[k]
            if e[0] == 'string': push(esc(cp.utf8(e[1])), 'S')
            elif e[0] == 'int': push(str(e[1]), 'I')
            elif e[0] == 'long': push(str(e[1]), 'I')
            elif e[0] == 'float': push(str(round(e[1] * 1000000)), 'F')
            elif e[0] == 'double': push(str(round(e[1] * 1000000)), 'F')
            else: raise SystemExit('ldc unsupported cp type %s' % e[0])
        elif op in (0x15, 0x16, 0x17, 0x18, 0x19):
            slot = b[i]; i += 1
            push('l%d' % slot, slot_types.get(slot, 'I'))
        elif 0x1a <= op <= 0x1d: push('l%d' % (op - 0x1a), slot_types.get(op - 0x1a, 'I'))
        elif 0x1e <= op <= 0x21: s0 = op - 0x1e; push('l%d' % s0, slot_types.get(s0, 'I'))
        elif 0x22 <= op <= 0x25: s0 = op - 0x22; push('l%d' % s0, slot_types.get(s0, 'F'))
        elif 0x26 <= op <= 0x29: s0 = op - 0x26; push('l%d' % s0, slot_types.get(s0, 'F'))
        elif 0x2a <= op <= 0x2d: s0 = op - 0x2a; push('l%d' % s0, slot_types.get(s0, 'I'))
        elif 0x36 <= op <= 0x3a:
            v, t = pop(); slot = b[i]; i += 1
            stmts.append('l%d = %s;' % (slot, v))
            stt = t if op == 0x3a else {0x36: 'I', 0x37: 'J', 0x38: 'F', 0x39: 'F'}[op]
            slot_types[slot] = stt
            if slot + 1 < locals_n: slot_types[slot + 1] = stt
        elif 0x3b <= op <= 0x3e:
            v, t = pop(); s0 = op - 0x3b; stmts.append('l%d = %s;' % (s0, v)); slot_types[s0] = 'I'
        elif 0x3f <= op <= 0x42:
            v, t = pop(); s0 = op - 0x3f; stmts.append('l%d = %s;' % (s0, v)); slot_types[s0] = 'I'
        elif 0x43 <= op <= 0x46:
            v, t = pop(); s0 = op - 0x43; stmts.append('l%d = %s;' % (s0, v)); slot_types[s0] = 'F'
        elif 0x47 <= op <= 0x4a:
            v, t = pop(); s0 = op - 0x47; stmts.append('l%d = %s;' % (s0, v)); slot_types[s0] = 'F'
        elif 0x4b <= op <= 0x4e:
            v, t = pop(); s0 = op - 0x4b; stmts.append('l%d = %s;' % (s0, v)); slot_types[s0] = t
        elif op == 0x84:
            idx, inc = b[i], struct.unpack('>b', b[i+1:i+2])[0]; i += 2
            stmts.append('l%d = l%d + %d;' % (idx, idx, inc))
        elif op in (0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b,
                    0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73):
            bv, bt = pop(); av, at = pop(); t = tmp('F' if op in (0x62, 0x63, 0x66, 0x67, 0x6a, 0x6b, 0x6e, 0x6f, 0x72, 0x73) else 'I')
            if bt == 'S' or at == 'S':
                if op == 0x60:
                    stmts.append('%s = %s + %s;' % (t, av, bv)); push(t, 'S'); t = None
                else:
                    raise SystemExit('java2a: unsupported string arithmetic')
            elif op in (0x62, 0x63):
                stmts.append('%s = %s + %s;' % (t, av, bv)); push(t, 'F'); t = None
            elif op in (0x66, 0x67):
                stmts.append('%s = %s - %s;' % (t, av, bv)); push(t, 'F'); t = None
            elif op in (0x6a, 0x6b):
                stmts.append('%s = jf_mul(%s, %s);' % (t, av, bv)); push(t, 'F'); t = None
            elif op in (0x6e, 0x6f):
                stmts.append('%s = jf_div(%s, %s);' % (t, av, bv)); push(t, 'F'); t = None
            elif op in (0x72, 0x73):
                stmts.append('%s = jf_rem(%s, %s);' % (t, av, bv)); push(t, 'F'); t = None
            else:
                o = {0x60: '+', 0x61: '+', 0x64: '-', 0x65: '-', 0x68: '*', 0x69: '*',
                     0x6c: '/', 0x6d: '/', 0x70: '%', 0x71: '%'}.get(op)
                if o:
                    stmts.append('%s = %s %s %s;' % (t, av, o, bv))
                else:
                    raise SystemExit('java2a: unhandled arith op 0x%02x' % op)
                push(t, 'I'); t = None
        elif op in (0x74, 0x75, 0x76, 0x77):
            av, at = pop(); t = tmp('F' if op in (0x76, 0x77) else 'I')
            if op in (0x76, 0x77): stmts.append('%s = -%s;' % (t, av)); push(t, 'F')
            else: stmts.append('%s = -%s;' % (t, av)); push(t, 'I')
        elif op in (0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d):
            bv, bt = pop(); av, at = pop(); t = tmp('I')
            if op in (0x78, 0x79): stmts.append('%s = %s << (%s & 63);' % (t, av, bv))
            elif op in (0x7a, 0x7b): stmts.append('%s = %s >> (%s & 63);' % (t, av, bv))
            elif op == 0x7c: stmts.append('%s = jf_ushr32(%s, %s);' % (t, av, bv))
            else: stmts.append('%s = %s >> (%s & 63);' % (t, av, bv))
            push(t, 'I')
        elif op in (0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83):
            bv, bt = pop(); av, at = pop(); t = tmp('I')
            o = '&' if op in (0x7e, 0x7f) else ('|' if op in (0x80, 0x81) else '^')
            stmts.append('%s = %s %s %s;' % (t, av, o, bv)); push(t, 'I')
        elif op == 0x57: pop()
        elif op == 0x59:
            v, t = pop(); push(v, t); push(v, t)
        elif op in (0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90):
            av, at = pop(); t = tmp()
            if op in (0x86, 0x87): stmts.append('%s = jf_from_int(%s);' % (t, av)); push(t, 'F')
            elif op in (0x8b, 0x8e): stmts.append('%s = jf_to_int(%s);' % (t, av)); push(t, 'I')
            elif op in (0x8c, 0x8f): stmts.append('%s = jf_to_int(%s);' % (t, av)); push(t, 'I')
            elif op == 0x89: stmts.append('%s = jf_to_int(%s);' % (t, av)); push(t, 'I')
            elif op == 0x8d: stmts.append('%s = %s;' % (t, av)); push(t, 'F')
            elif op == 0x90: stmts.append('%s = %s;' % (t, av)); push(t, 'F')
            else: stmts.append('%s = %s;' % (t, av)); push(t, 'I')
        elif op in (0x91, 0x92, 0x93):
            av, at = pop(); t = tmp('I')
            fn = {0x91: 'jf_i2b', 0x92: 'jf_i2c', 0x93: 'jf_i2s'}[op]
            stmts.append('%s = %s(%s);' % (t, fn, av)); push(t, 'I')
        elif op in (0x94, 0x95, 0x96, 0x97, 0x98):
            bv, bt = pop(); av, at = pop(); t = tmp('I')
            stmts.append('%s = jf_cmp(%s, %s);' % (t, av, bv)); push(t, 'I')
        elif (0x99 <= op <= 0x9e) or (0x9f <= op <= 0xa4) or op in (0xc6, 0xc7):
            off = struct.unpack('>h', b[i:i+2])[0]; i += 2
            tgt = (i - 3) + off
            cmp2 = {0x9f: '==', 0xa0: '!=', 0xa1: '<', 0xa2: '>=', 0xa3: '>', 0xa4: '<=', 0xc6: '==', 0xc7: '!='}
            cmp1 = {0x99: '==', 0x9a: '!=', 0x9b: '<', 0x9c: '>=', 0x9d: '>', 0x9e: '<='}
            if op in (0xc6, 0xc7):
                av, at = pop(); stmts.append('if (%s %s 0) { pc = %d; continue; }' % (av, cmp2[op], tgt))
            elif op <= 0x9e:
                av, at = pop(); stmts.append('if (%s %s 0) { pc = %d; continue; }' % (av, cmp1[op], tgt))
            else:
                bv, bt = pop(); av, at = pop()
                if at == 'S' or bt == 'S':
                    stmts.append('if (%s %s %s) { pc = %d; continue; }' % (av, '==' if op == 0x9f else '!=', bv, tgt))
                else:
                    stmts.append('if (%s %s %s) { pc = %d; continue; }' % (av, cmp2[op], bv, tgt))
        elif op in (0xa5, 0xa6):
            off = struct.unpack('>h', b[i:i+2])[0]; i += 2
            tgt = (i - 3) + off
            bv, bt = pop(); av, at = pop()
            stmts.append('if (%s %s %s) { pc = %d; continue; }' % (av, '==' if op == 0xa5 else '!=', bv, tgt))
        elif op == 0xa7:
            off = struct.unpack('>h', b[i:i+2])[0]; i += 2
            stmts.append('pc = %d; continue;' % ((i - 3) + off))
        elif op == 0xb2:  # getstatic
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            if c == 'java/lang/System' and nm in ('out', 'err'):
                push('0', 'OUT')
            elif c == info['name']:
                push('jg_' + nm, norm(d))
            else:
                raise SystemExit('unsupported getstatic %s.%s' % (c, nm))
        elif op == 0xb3:  # putstatic
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            if c == info['name']:
                v, t = pop(); stmts.append('jg_%s = %s;' % (nm, v))
            else:
                raise SystemExit('unsupported putstatic %s.%s' % (c, nm))
        elif op == 0xb4:  # getfield
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            obj, ot = pop()
            sl = field_slot(nm, d)
            if sl is None: raise SystemExit('unsupported getfield %s.%s' % (c, nm))
            t = tmp(norm(d)); stmts.append('%s = %s[%d];' % (t, obj, sl)); push(t, norm(d))
        elif op == 0xb5:  # putfield
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            c, (nm, d) = cp.member(k)
            v, vt = pop(); obj, ot = pop()
            sl = field_slot(nm, d)
            if sl is None: raise SystemExit('unsupported putfield %s.%s' % (c, nm))
            if vt == 'S': raise SystemExit('java2a: String object fields are not supported')
            stmts.append('%s[%d] = %s;' % (obj, sl, v))
        elif op in (0xb6, 0xb7, 0xb8, 0xb9):
            k = struct.unpack('>H', b[i:i+2])[0]
            if op == 0xb9: i += 4
            else: i += 2
            c, (nm, d) = cp.member(k)
            ps_d, r_d = parse_desc(d)
            handled = True
            if c == 'java/io/PrintStream' and nm in ('println', 'print'):
                if not ps_d:
                    recv, rt = pop()
                    stmts.append('print("");')
                else:
                    v, t = pop()
                    recv, rt = pop()
                    if t == 'F': stmts.append('jf_print(%s);' % v)
                    elif t == 'S': stmts.append('print(%s);' % v)
                    else: stmts.append('print(to_str(%s));' % v)
            elif c == 'java/lang/StringBuilder':
                if nm == '<init>':
                    recv, rt = pop()
                    if ps_d:
                        v, t = pop()
                        stmts.append('%s = %s;' % (recv, vstr(v, t)))
                elif nm == 'append':
                    v, t = pop(); recv, rt = pop()
                    stmts.append('%s = %s + %s;' % (recv, recv, vstr(v, t)))
                    push(recv, 'SB')
                elif nm == 'toString':
                    recv, rt = pop(); t = tmp('S'); stmts.append('%s = %s;' % (t, recv)); push(t, 'S')
                else: handled = False
            elif c == 'java/lang/String':
                if nm == 'length':
                    s, st = pop(); t = tmp('I'); stmts.append('%s = str_len(%s);' % (t, s)); push(t, 'I')
                elif nm == 'equals':
                    bv, bt = pop(); av, at = pop(); t = tmp('I')
                    stmts.append('%s = str_eq(%s, %s);' % (t, av, bv)); push(t, 'I')
                elif nm == 'concat':
                    bv, bt = pop(); av, at = pop(); t = tmp('S')
                    stmts.append('%s = %s + %s;' % (t, av, bv)); push(t, 'S')
                elif nm == 'toString':
                    av, at = pop(); push(av, 'S')
                else: handled = False
            elif op == 0xb8 and c == 'java/lang/Integer' and nm == 'toString':
                v, t = pop(); r = tmp('S'); stmts.append('%s = to_str(%s);' % (r, v)); push(r, 'S')
            elif c == info['name'] or op in (0xb6, 0xb7):
                mdl = all_methods.get((nm, d))
                if mdl is None:
                    if c == 'java/lang/Object' and nm == '<init>':
                        pop(); mdl = None
                    else:
                        handled = False
                if handled and mdl is not None:
                    args = [pop() for _ in ps_d][::-1]
                    if not mdl['static']:
                        recv, rt = pop(); args = [recv] + [a[0] for a in args]
                    else:
                        args = [a[0] for a in args]
                    fn = mangle(nm, d)
                    if r_d == 'V':
                        stmts.append('%s(%s);' % (fn, ', '.join(args)))
                    else:
                        t = tmp(r_d); stmts.append('%s = %s(%s);' % (t, fn, ', '.join(args))); push(t, r_d)
            else:
                handled = False
            if not handled:
                raise SystemExit('unsupported invoke 0x%02x %s.%s%s' % (op, c, nm, d))
        elif op == 0xba:  # invokedynamic
            k = struct.unpack('>H', b[i:i+2])[0]; i += 4
            e = cp.e[k]
            bs_idx, nat_idx = e[1]
            iname, idesc = cp.nat(nat_idx)
            ps_d, r_d = parse_desc(idesc)
            mh_idx, bargs = info['bootstrap'][bs_idx]
            mhe = cp.e[mh_idx]
            ref_idx = mhe[1][1]
            be = cp.e[ref_idx]
            if be[0] == 'imethod':
                bc, (bm, _bd) = cp.member(ref_idx)
            else:
                bc, (bm, _bd) = cp.member(ref_idx)
            args = [pop() for _ in ps_d][::-1]
            pieces = []
            if bm == 'makeConcatWithConstants':
                recipe = cp.utf8(bargs[0]) if bargs else ''
                ai = 0; ci = 1
                lit = ''
                def flush_lit():
                    nonlocal lit
                    if lit: pieces.append(esc(lit)); lit = ''
                for ch in recipe:
                    if ch == '\x01':
                        flush_lit()
                        if ai >= len(args): raise SystemExit('java2a: concat recipe arg underflow')
                        av, at = args[ai]; ai += 1
                        pieces.append(vstr(av, at))
                    elif ch == '\x02':
                        flush_lit()
                        ce = cp.e[bargs[ci]]; ci += 1
                        if ce[0] == 'string': lit += cp.utf8(ce[1])
                        elif ce[0] in ('int', 'long'): lit += str(ce[1])
                        elif ce[0] in ('float', 'double'): lit += ('%g' % ce[1])
                        else: raise SystemExit('java2a: unsupported concat constant %s' % ce[0])
                    else:
                        lit += ch
                flush_lit()
            elif bm == 'makeConcat':
                for av, at in args:
                    pieces.append(vstr(av, at))
            else:
                raise SystemExit('java2a: unsupported indy bootstrap %s.%s' % (bc, bm))
            expr = ' + '.join(pieces) if pieces else '""'
            t = tmp('S'); stmts.append('%s = %s;' % (t, expr)); push(t, 'S')
        elif op == 0xbb:  # new
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
            cls = cp.cls(k)
            if cls == 'java/lang/StringBuilder':
                t = tmp('SB'); stmts.append('%s = "";' % t); push(t, 'SB')
            elif cls == info['name']:
                nf0 = len([f for f in info['fields'] if not f['static']])
                on = 'o%d' % obj_counter[0]; obj_counter[0] += 1
                obj_decls.append((on, nf0 + 1))
                push(on, 'OBJ')
            else:
                raise SystemExit('unsupported new %s' % cls)
        elif op in (0xac, 0xad, 0xae, 0xaf, 0xb0):
            v, t = pop()
            if ret == 'S' or t == 'S':
                stmts.append('return %s;' % v)
            else:
                stmts.append('return %s;' % v)
            stmts.append('pc = -1; continue;')
        elif op == 0xb1:
            stmts.append('return %s;' % ('""' if ret == 'S' else '0'))
            stmts.append('pc = -1; continue;')
        elif op == 0xc0:  # checkcast
            k = struct.unpack('>H', b[i:i+2])[0]; i += 2
        elif op == 0xbf:
            raise SystemExit('java2a: athrow not supported')
        else:
            raise SystemExit('unsupported java opcode 0x%02x at %d in %s%s' % (op, i - 1, name, desc))
    if cur[0] is not None and stmts:
        blocks.append((cur[0], list(stmts)))
    # build declarations
    int_locals = []; str_locals = []
    param_slot_ids = set(x[0] for x in param_slots)
    for s0 in range(locals_n):
        if s0 in param_slot_ids: continue
        t = slot_types.get(s0, 'I')
        (str_locals if t in ('S', 'SB') else int_locals).append('l%d' % s0)
    decl_lines = []
    if int_locals: decl_lines.append('  int ' + ', '.join('%s = 0' % x for x in int_locals) + ';')
    if str_locals: decl_lines.append('  string ' + ', '.join('%s = ""' % x for x in str_locals) + ';')
    ti_int = [t for t in temp_order if temps[t] not in ('S', 'SB')]
    ti_str = [t for t in temp_order if temps[t] in ('S', 'SB')]
    if ti_int: decl_lines.append('  int ' + ', '.join(ti_int) + ';')
    if ti_str: decl_lines.append('  string ' + ', '.join('%s = ""' % t for t in ti_str) + ';')
    for on, sz in obj_decls:
        decl_lines.append('  int %s[%d];' % (on, sz))
    decl_lines.append('  int pc = 0;')
    fn_name = mangle('main' if name == 'main' else name, desc_key)
    arg_decls = []
    for si, t in param_slots:
        arg_decls.append('%s l%d' % (jtype(t), si))
    ret_decl = 'string' if ret == 'S' else 'int'
    out = ['%s %s(%s) {' % (ret_decl, fn_name, ', '.join(arg_decls))]
    out.extend(decl_lines)
    out.append('  while (pc >= 0) {')
    first = True
    for off, st in blocks:
        kw = 'if' if first else 'else if'
        first = False
        out.append('  %s (pc == %d) {' % (kw, off))
        out.extend('    ' + x for x in st)
        out.append('  }')
    out.append('  }')
    out.append('  return %s;' % ('""' if ret == 'S' else '0'))
    out.append('}')
    return out

def main():
    a = sys.argv[1:]
    if len(a) < 3 or a[1] != '-o':
        print(__doc__); sys.exit(2)
    b = open(a[0], 'rb').read()
    assert b[:4] == b'\xca\xfe\xba\xbe', 'not a .class file'
    cp, methods, info = parse_class(b)
    all_methods = {}
    for m in methods:
        if m['code'] is not None:
            all_methods[(m['name'], m['desc'])] = m
    out = ['/* translated from %s by java2a.py */' % a[0]]
    # static fields (default-initialized)
    for f in info['fields']:
        if f['static']:
            t = norm(f['desc'])
            out.append('%s jg_%s = %s;' % (jtype(t), f['name'], '""' if t == 'S' else '0'))
    out.append(PRELUDE.strip())
    obj_counter = [0]
    for m in methods:
        if m['code'] is None: continue
        if m['name'] == 'main':
            out.extend(translate_method(cp, info, m, all_methods, obj_counter))
        elif m['name'] in ('<init>', '<clinit>') or (m['acc'] & 0x0001) or True:
            try:
                out.extend(translate_method(cp, info, m, all_methods, obj_counter))
            except SystemExit as e:
                if m['name'] in ('main', '<clinit>'):
                    raise
                print('java2a: skipped %s%s (%s)' % (m['name'], m['desc'], e), file=sys.stderr)
    out.append('int main() {')
    if ('<clinit>', '()V') in all_methods:
        out.append('  %s();' % mangle('<clinit>', '()V'))
    out.append('  %s();' % mangle('main', '()V'))
    out.append('  return 0;')
    out.append('}')
    open(a[2], 'w').write('\n'.join(out) + '\n')
    print('java2a: translated -> %s' % a[2])

main()
