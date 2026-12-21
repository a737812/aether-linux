#!/usr/bin/env python3
"""wasm2a.py — translate a WebAssembly (MVP binary) module subset to Aether-C (.a),
which `abcc` compiles to AetherRT bytecode (.abc).

Supported: i32/i64 locals & globals, arithmetic/bitwise/shift/rotate, comparisons,
if/else, block/loop/br/br_if (structured, to any enclosing label), call (own funcs +
env.print(int) import), select, drop, return, unreachable, nop, and a byte-addressed
linear memory (i32/i64 load/store, 8/16/32/64-bit, data segments, memory.size/grow).
Not supported (clear error): float ops, call_indirect, block/if result types.
Usage: wasm2a.py in.wasm -o out.a"""
import sys

def uleb(b, i):
    r = 0; s = 0
    while True:
        x = b[i]; i += 1
        r |= (x & 0x7f) << s
        if not (x & 0x80): return r, i
        s += 7
def sleb(b, i):
    r = 0; s = 0
    while True:
        x = b[i]; i += 1
        r |= (x & 0x7f) << s; s += 7
        if not (x & 0x80):
            if x & 0x40: r -= 1 << s
            return r, i

class Mod: pass

def parse(b):
    m = Mod(); m.types=[]; m.funcs=[]; m.imports=[]; m.exports={}; m.bodies=[]
    m.globals=[]; m.gtypes=[]; m.min_pages=1; m.data=[]
    assert b[:4] == b'\0asm', 'not a wasm module'
    i = 8
    while i < len(b):
        sec = b[i]; i += 1
        size, i = uleb(b, i)
        end = i + size
        if sec == 1:
            n, i = uleb(b, i)
            for _ in range(n):
                assert b[i] == 0x60; i += 1
                np, i = uleb(b, i); ps = list(b[i:i+np]); i += np
                nr, i = uleb(b, i); rs = list(b[i:i+nr]); i += nr
                m.types.append((ps, rs))
        elif sec == 2:
            n, i = uleb(b, i)
            for _ in range(n):
                l, i = uleb(b, i); mod = b[i:i+l].decode(); i += l
                l, i = uleb(b, i); nm = b[i:i+l].decode(); i += l
                kind = b[i]; i += 1
                if kind == 0:
                    ti, i = uleb(b, i); m.imports.append((mod, nm, ti))
                else:
                    raise SystemExit('unsupported import kind %d' % kind)
        elif sec == 3:
            n, i = uleb(b, i)
            for _ in range(n):
                ti, i = uleb(b, i); m.funcs.append(ti)
        elif sec == 5:  # memory
            n, i = uleb(b, i)
            if n:
                flags, i = uleb(b, i)
                mn, i = uleb(b, i)
                if flags & 1:
                    _mx, i = uleb(b, i)
                m.min_pages = mn
        elif sec == 6:  # globals
            n, i = uleb(b, i)
            for _ in range(n):
                ty = b[i]; mut = b[i+1]; i += 2
                if ty not in (0x7f, 0x7e):
                    raise SystemExit('unsupported global type 0x%x (only i32/i64)' % ty)
                op = b[i]; i += 1
                if op == 0x41 or op == 0x42:
                    v, i = sleb(b, i)
                    init = ('const', v)
                else:
                    raise SystemExit('unsupported global init opcode 0x%x' % op)
                assert b[i] == 0x0b, 'unsupported global init end'
                i += 1
                m.globals.append(init); m.gtypes.append(ty)
        elif sec == 7:
            n, i = uleb(b, i)
            for _ in range(n):
                l, i = uleb(b, i); nm = b[i:i+l].decode(); i += l
                kind = b[i]; i += 1
                idx, i = uleb(b, i)
                if kind == 0: m.exports[nm] = idx
        elif sec == 10:
            n, i = uleb(b, i)
            for _ in range(n):
                sz, i = uleb(b, i)
                m.bodies.append(b[i:i+sz]); i += sz
        elif sec == 11:  # data
            n, i = uleb(b, i)
            for _ in range(n):
                flags, i = uleb(b, i)
                if flags == 0:
                    assert b[i] == 0x41, 'unsupported data offset expr'
                    off, i = sleb(b, i + 1)
                    assert b[i] == 0x0b; i += 1
                    sz, i = uleb(b, i)
                    m.data.append((off, b[i:i+sz])); i += sz
                elif flags == 2:
                    _mi, i = uleb(b, i)
                    assert b[i] == 0x41
                    off, i = sleb(b, i + 1)
                    assert b[i] == 0x0b; i += 1
                    sz, i = uleb(b, i)
                    m.data.append((off, b[i:i+sz])); i += sz
                elif flags == 1:
                    sz, i = uleb(b, i); i += sz
                else:
                    raise SystemExit('unsupported data segment flags %d' % flags)
        i = end
    return m

class Fn:
    def __init__(self, name, nparams, nlocals):
        self.name = name; self.nparams = nparams; self.nlocals = nlocals
        self.stmts = []; self.stack = []; self.ntemp = 0; self.ntempf = 0
    def emit(self, s): self.stmts.append(s)

MEM_HELPERS = r"""
int wmask(int a) { int m = a % WMEM_SIZE; if (m < 0) { m = m + WMEM_SIZE; } return m; }
int wm_ld8u(int a) { return wmem[wmask(a)] & 255; }
int wm_ld8s(int a) { int v = wm_ld8u(a); if (v >= 128) { v = v - 256; } return v; }
int wm_ld16u(int a) { return wm_ld8u(a) | (wm_ld8u(a + 1) << 8); }
int wm_ld16s(int a) { int v = wm_ld16u(a); if (v >= 32768) { v = v - 65536; } return v; }
int wm_ld32(int a) { return wm_ld16u(a) | (wm_ld16u(a + 2) << 16); }
int wm_ld64(int a) { int lo = wm_ld32(a) & 4294967295; int hi = wm_ld32(a + 4) & 4294967295; return lo + hi * 4294967296; }
int wm_st8(int a, int v) { wmem[wmask(a)] = v & 255; return 0; }
int wm_st16(int a, int v) { wm_st8(a, v); wm_st8(a + 1, v >> 8); return 0; }
int wm_st32(int a, int v) { wm_st16(a, v); wm_st16(a + 2, v >> 16); return 0; }
int wm_st64(int a, int v) { wm_st32(a, v); wm_st32(a + 4, v >> 32); return 0; }
int wm_u32(int v) { return v & 4294967295; }
int wm_divs(int a, int b) { if (b == 0) { return 0; } return a / b; }
int wm_rems(int a, int b) { if (b == 0) { return 0; } return a % b; }
int wm_divu(int a, int b) { b = wm_u32(b); if (b == 0) { return 0; } return wm_u32(a) / b; }
int wm_remu(int a, int b) { b = wm_u32(b); if (b == 0) { return 0; } return wm_u32(a) % b; }
int wm_shru(int a, int b) { return wm_u32(a) >> (b & 31); }
int wm_clz32(int x) { x = wm_u32(x); if (x == 0) { return 32; } int n = 0; int bit = 2147483648; while ((x & bit) == 0) { n = n + 1; bit = bit >> 1; } return n; }
int wm_ctz32(int x) { x = wm_u32(x); if (x == 0) { return 32; } int n = 0; while ((x & 1) == 0) { n = n + 1; x = x >> 1; } return n; }
int wm_pop32(int x) { x = wm_u32(x); int n = 0; while (x != 0) { n = n + (x & 1); x = x >> 1; } return n; }
int wm_rotl32(int x, int n) { x = wm_u32(x); n = n & 31; if (n == 0) { return x; } return wm_u32((x << n) | (x >> (32 - n))); }
int wm_rotr32(int x, int n) { x = wm_u32(x); n = n & 31; if (n == 0) { return x; } return wm_u32((x >> n) | (x << (32 - n))); }
int wm_ltu(int a, int b) { return wm_u32(a) < wm_u32(b); }
int wm_gtu(int a, int b) { return wm_u32(a) > wm_u32(b); }
int wm_leu(int a, int b) { return wm_u32(a) <= wm_u32(b); }
int wm_geu(int a, int b) { return wm_u32(a) >= wm_u32(b); }
int wm_ult64(int a, int b) { if (a < 0) { if (b < 0) { return a < b; } return 0; } if (b < 0) { return 1; } return a < b; }
int wm_ugt64(int a, int b) { return wm_ult64(b, a); }
int wm_ule64(int a, int b) { return 1 - wm_ugt64(a, b); }
int wm_uge64(int a, int b) { return 1 - wm_ult64(a, b); }
int wm_grow(int d) { return -1; }
"""

def compile_func(m, fidx, name, body):
    nimp = len(m.imports)
    ti = m.funcs[fidx - nimp]
    ps, rs = m.types[ti]
    if any(t not in (0x7f, 0x7e) for t in ps) or any(t not in (0x7f, 0x7e) for t in rs):
        raise SystemExit('wasm: %s uses float params/result (unsupported)' % name)
    b = body; i = 0
    nloc, i = uleb(b, i)
    nlocals = len(ps)
    for _ in range(nloc):
        cnt, i = uleb(b, i); ty = b[i]; i += 1
        nlocals += cnt
    fn = Fn(name, len(ps), nlocals)
    ctrl = []
    def tmp():
        t = 't%d' % fn.ntemp; fn.ntemp += 1; return t
    def newflag():
        t = 'f%d' % fn.ntempf; fn.ntempf += 1; return t
    def push(v): fn.stack.append(v)
    def pop(): return fn.stack.pop()
    def emit(s): fn.stmts.append(s)
    def propagate():
        # forward branch flags outward: loops restart, blocks/ifs exit
        for idx in range(len(ctrl) - 1, -1, -1):
            f = ctrl[idx]['flag']
            if ctrl[idx]['kind'] == 'loop' and idx == len(ctrl) - 1:
                emit('if (%s != 0) { %s = 0; continue; }' % (f, f))
            else:
                emit('if (%s != 0) { break; }' % f)
    def do_br(d, cond=None):
        if d > len(ctrl):
            raise SystemExit('wasm: invalid branch depth %d' % d)
        if d == len(ctrl):
            if rs:
                if cond is not None:
                    v = pop()
                    emit('if (%s) { return %s; }' % (cond, v))
                else:
                    v = pop()
                    emit('return %s;' % v)
            else:
                emit('if (%s) { return 0; }' % cond if cond is not None else 'return 0;')
            return
        fr = ctrl[len(ctrl) - 1 - d]
        if d == 0 and fr['kind'] == 'loop':
            emit(('if (%s) { continue; }' % cond) if cond is not None else 'continue;')
            return
        f = fr['flag']
        if cond is not None:
            emit('if (%s) { %s = 1; break; }' % (cond, f))
        else:
            emit('%s = 1; break;' % f)
    def load_addr():
        nonlocal i
        _al, i = uleb(b, i); off, i = uleb(b, i)
        a = pop()
        if off:
            t = tmp(); emit('%s = %s + %d;' % (t, a, off)); return t
        return a
    end = len(b)
    ended = False
    while i < end and not ended:
        op = b[i]; i += 1
        if op in (0x41, 0x42):  # i32/i64.const
            v, i = sleb(b, i); t = tmp(); emit('%s = %d;' % (t, v)); push(t)
        elif op in (0x20, 0x21, 0x22):  # local.get/set/tee
            idx, i = uleb(b, i)
            if op == 0x20: push('l%d' % idx)
            else:
                v = pop(); t = tmp(); emit('%s = %s;' % (t, v)); emit('l%d = %s;' % (idx, t))
                if op == 0x22: push('l%d' % idx)
        elif op in (0x23, 0x24):  # global.get/set
            gi, i = uleb(b, i)
            if gi >= len(m.globals): raise SystemExit('wasm: bad global index')
            if op == 0x23: push('gw%d' % gi)
            else: emit('gw%d = %s;' % (gi, pop()))
        elif op == 0x1b:  # select
            c = pop(); bv = pop(); av = pop(); t = tmp()
            emit('%s = %s; if (%s) { %s = %s; }' % (t, bv, c, t, av)); push(t)
        elif op == 0x1a: pop()
        elif op == 0x01: pass
        elif op == 0x00: emit('exit(1);')
        elif op in (0x45, 0x50):  # i32/i64.eqz
            a = pop(); t = tmp(); emit('%s = (%s == 0);' % (t, a)); push(t)
        elif (0x46 <= op <= 0x4f) or (0x51 <= op <= 0x5a):
            b2 = pop(); a = pop(); t = tmp()
            smap = {0x46: '(%s == %s)', 0x47: '(%s != %s)', 0x48: '(%s < %s)', 0x4a: '(%s > %s)',
                    0x4c: '(%s <= %s)', 0x4e: '(%s >= %s)',
                    0x51: '(%s == %s)', 0x52: '(%s != %s)', 0x53: '(%s < %s)', 0x55: '(%s > %s)',
                    0x57: '(%s <= %s)', 0x59: '(%s >= %s)',
                    0x49: 'wm_ltu(%s, %s)', 0x4b: 'wm_gtu(%s, %s)', 0x4d: 'wm_leu(%s, %s)', 0x4f: 'wm_geu(%s, %s)',
                    0x54: 'wm_ult64(%s, %s)', 0x56: 'wm_ugt64(%s, %s)', 0x58: 'wm_ule64(%s, %s)', 0x5a: 'wm_uge64(%s, %s)'}
            emit('%s = %s;' % (t, smap[op] % (a, b2))); push(t)
        elif op in (0x67, 0x68, 0x69):  # i32 clz/ctz/popcnt
            a = pop(); t = tmp()
            emit('%s = %s(%s);' % (t, {0x67: 'wm_clz32', 0x68: 'wm_ctz32', 0x69: 'wm_pop32'}[op], a)); push(t)
        elif op in (0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
                    0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a):
            b2 = pop(); a = pop(); t = tmp()
            simple = {0x6a: '+', 0x6b: '-', 0x6c: '*', 0x71: '&', 0x72: '|', 0x73: '^', 0x74: '<<', 0x75: '>>',
                      0x7c: '+', 0x7d: '-', 0x7e: '*', 0x83: '&', 0x84: '|', 0x85: '^', 0x86: '<<', 0x87: '>>'}
            if op in simple:
                emit('%s = (%s %s %s);' % (t, a, simple[op], b2))
            elif op in (0x6d, 0x7f): emit('%s = wm_divs(%s, %s);' % (t, a, b2))
            elif op in (0x6f, 0x81): emit('%s = wm_rems(%s, %s);' % (t, a, b2))
            elif op == 0x6e: emit('%s = wm_divu(%s, %s);' % (t, a, b2))
            elif op == 0x70: emit('%s = wm_remu(%s, %s);' % (t, a, b2))
            elif op == 0x76: emit('%s = wm_shru(%s, %s);' % (t, a, b2))
            elif op == 0x80: emit('%s = wm_divs(%s, %s);' % (t, a, b2))
            elif op == 0x82: emit('%s = wm_rems(%s, %s);' % (t, a, b2))
            elif op == 0x88: emit('%s = (%s >> (%s & 63));' % (t, a, b2))
            elif op in (0x77, 0x89): emit('%s = wm_rotl32(%s, %s);' % (t, a, b2))
            elif op in (0x78, 0x8a): emit('%s = wm_rotr32(%s, %s);' % (t, a, b2))
            else: raise SystemExit('unsupported wasm numeric op 0x%x' % op)
            push(t)
        elif 0xa7 <= op <= 0xbf:  # integer conversions / reinterpret
            if op in (0xa7, 0xac, 0xad, 0xbc, 0xbd, 0xbe, 0xbf):
                a = pop(); t = tmp(); emit('%s = %s;' % (t, a)); push(t)
            else:
                raise SystemExit('unsupported wasm float conversion op 0x%x' % op)
        elif op in (0xc0, 0xc1, 0xc2, 0xc3, 0xc4):  # i32.extend8_s/16_s, i64.extend8_s/16_s/32_s
            a = pop(); t = tmp(); mask = {0xc0: 256, 0xc1: 65536, 0xc2: 256, 0xc3: 65536, 0xc4: 4294967296}[op]
            half = mask // 2
            emit('%s = %s %% %d; if (%s < 0) { %s = %s + %d; } if (%s >= %d) { %s = %s - %d; }' % (
                t, a, mask, t, t, t, mask, t, half, t, t, mask))
            push(t)
        elif op == 0x04:  # if
            cond = pop()
            bt = b[i]; i += 1
            if bt != 0x40:
                raise SystemExit('wasm: if with result type not supported')
            f = newflag(); emit('%s = 0;' % f)
            emit('if (%s) { while (1) {' % cond)
            ctrl.append({'kind': 'if', 'flag': f, 'els': False})
        elif op == 0x05:  # else
            if not ctrl or ctrl[-1]['kind'] != 'if': raise SystemExit('wasm: stray else')
            emit('break; } } else { while (1) {')
            ctrl[-1]['els'] = True
        elif op == 0x02:  # block
            bt = b[i]; i += 1
            if bt != 0x40:
                raise SystemExit('wasm: block with result type not supported')
            f = newflag(); emit('%s = 0;' % f)
            emit('while (1) {')
            ctrl.append({'kind': 'block', 'flag': f, 'els': False})
        elif op == 0x03:  # loop
            bt = b[i]; i += 1
            if bt != 0x40:
                raise SystemExit('wasm: loop with result type not supported')
            f = newflag(); emit('%s = 0;' % f)
            emit('while (1) {')
            ctrl.append({'kind': 'loop', 'flag': f, 'els': False})
        elif op == 0x0b:  # end
            if not ctrl:
                ended = True; break
            fr = ctrl.pop()
            if fr['kind'] == 'loop':
                emit('if (%s != 0) { %s = 0; continue; } break; }' % (fr['flag'], fr['flag']))
            else:
                emit('break; }')
                if fr['kind'] == 'if':
                    emit('}')
            propagate()
        elif op == 0x0c:  # br
            d, i = uleb(b, i)
            do_br(d)
        elif op == 0x0d:  # br_if
            d, i = uleb(b, i); cond = pop()
            do_br(d, cond)
        elif op == 0x0f:  # return
            if fn.stack and rs:
                v = pop(); emit('return %s;' % v)
            else:
                emit('return 0;')
        elif op == 0x10:  # call
            ci, i = uleb(b, i)
            if ci < nimp:
                mod, nm, ti2 = m.imports[ci]
                ps2, rs2 = m.types[ti2]
                args = [pop() for _ in ps2][::-1]
                if nm == 'print':
                    fn.emit('print(to_str(%s));' % args[0])
                else: raise SystemExit('unsupported import call %s.%s' % (mod, nm))
            else:
                ti2 = m.funcs[ci - nimp]; ps2, rs2 = m.types[ti2]
                args = [pop() for _ in ps2][::-1]
                t = tmp(); fn.emit('%s = wf%d(%s);' % (t, ci - nimp, ', '.join(args)))
                if rs2: push(t)
        elif op in (0x28, 0x29, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35):
            a = load_addr(); t = tmp()
            h = {0x28: 'wm_ld32', 0x29: 'wm_ld64', 0x2c: 'wm_ld8s', 0x2d: 'wm_ld8u',
                 0x2e: 'wm_ld16s', 0x2f: 'wm_ld16u', 0x30: 'wm_ld8s', 0x31: 'wm_ld8u',
                 0x32: 'wm_ld16s', 0x33: 'wm_ld16u', 0x34: 'wm_ld32', 0x35: 'wm_ld32'}[op]
            emit('%s = %s(%s);' % (t, h, a)); push(t)
        elif op in (0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e):
            v = pop(); a = load_addr(); t = tmp()
            h = {0x36: 'wm_st32', 0x37: 'wm_st64', 0x38: 'wm_st32', 0x39: 'wm_st64',
                 0x3a: 'wm_st8', 0x3b: 'wm_st16', 0x3c: 'wm_st8', 0x3d: 'wm_st16', 0x3e: 'wm_st32'}[op]
            emit('%s = %s(%s, %s);' % (t, h, a, v))
        elif op == 0x3f:  # memory.size
            _ai, i = uleb(b, i); t = tmp(); emit('%s = WMEM_PAGES;' % t); push(t)
        elif op == 0x40:  # memory.grow
            _ai, i = uleb(b, i); d = pop(); t = tmp(); emit('%s = wm_grow(%s);' % (t, d)); push(t)
        elif op in (0x43, 0x44, 0x41 + 0x200):
            raise SystemExit('unsupported wasm float const in %s' % name)
        else:
            raise SystemExit('unsupported wasm opcode 0x%x at %d in %s' % (op, i - 1, name))
    if rs and fn.stack:
        fn.emit('return %s;' % fn.stack[-1])
    return fn

def main():
    a = sys.argv[1:]
    if len(a) < 3 or a[1] != '-o':
        print(__doc__); sys.exit(2)
    src, outp = a[0], a[2]
    m = parse(open(src, 'rb').read())
    nimp = len(m.imports)
    fns = []
    for k, body in enumerate(m.bodies):
        fns.append(compile_func(m, nimp + k, 'wf%d' % k, body))
    pages = max(1, min(4, m.min_pages))
    size = pages * 65536
    out = ['/* translated from %s by wasm2a.py */' % src]
    out.append('int wmem[%d];' % size)
    for gi, (kind, gv) in enumerate(m.globals):
        out.append('int gw%d = %d;' % (gi, gv))
    helpers = MEM_HELPERS.replace('WMEM_SIZE', str(size)).replace('WMEM_PAGES', str(pages))
    out.append(helpers.strip())
    for k, fn in enumerate(fns):
        ti = m.funcs[k]; ps, rs = m.types[ti]
        loc = ['l%d = 0' % j for j in range(fn.nparams, fn.nlocals)]
        temps = ['t%d' % j for j in range(fn.ntemp)]
        flags = ['f%d' % j for j in range(fn.ntempf)]
        decl = temps + flags + loc
        args = ', '.join('int l%d' % j for j in range(len(ps)))
        out.append('int wf%d(%s) {' % (k, args))
        if decl: out.append('  int ' + ', '.join(decl) + ';')
        for s in fn.stmts: out.append('  ' + s)
        out.append('  return 0;')
        out.append('}')
    if m.data:
        out.append('int win_data() {')
        for off, data in m.data:
            for j2, bv in enumerate(data):
                out.append('  wmem[%d] = %d;' % (off + j2, bv))
        out.append('  return 0;')
        out.append('}')
    entry = None
    for nm, idx in m.exports.items():
        if idx >= nimp:
            entry = (nm, idx - nimp)
            if nm == 'main': break
    out.append('int main() {')
    if m.data: out.append('  int _d = win_data();')
    if entry:
        fk = entry[1]; fn = fns[fk]; ps, rs = m.types[m.funcs[fk]]
        if len(ps) == 0:
            out.append('  int r = wf%d();' % fk)
            out.append('  print("wasm ' + entry[0] + ' = " + to_str(r));')
        else:
            out.append('  print("wasm entry takes args (not supported)");')
    else:
        out.append('  print("no exported function");')
    out.append('  return 0;')
    out.append('}')
    open(outp, 'w').write('\n'.join(out) + '\n')
    print('wasm2a: translated %d function(s) -> %s' % (len(fns), outp))

main()
