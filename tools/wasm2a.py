#!/usr/bin/env python3
"""wasm2a.py — translate a WebAssembly (MVP binary) module subset to Aether-C (.a),
which `abcc` compiles to AetherRT bytecode (.abc). Supported: i32 locals, arithmetic,
comparisons, if/else, block/loop/br/br_if, call (own funcs + env.print(int) import).
Usage: wasm2a.py in.wasm -o out.a"""
import sys, struct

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
    m = Mod(); m.types=[]; m.funcs=[]; m.imports=[]; m.exports={}; m.bodies=[]; m.globals=[]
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
        elif sec == 6:
            n, i = uleb(b, i)
            for _ in range(n):
                ty = b[i]; mut = b[i+1]; i += 2
                # init expr: i32.const N end (only this form supported)
                assert b[i] == 0x41, 'unsupported global init'
                v, i = sleb(b, i + 1)
                assert b[i] == 0x0b, 'unsupported global init end'
                i += 1
                m.globals.append(v)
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
        i = end
    return m

class Fn:
    def __init__(self, name, nparams, nlocals):
        self.name = name; self.nparams = nparams; self.nlocals = nlocals
        self.stmts = []; self.stack = []; self.ntemp = 0; self.ctrl = []; self.nlab = 0
    def tmp(self):
        t = 't%d' % self.ntemp; self.ntemp += 1; return t
    def emit(self, s): self.stmts.append(s)
    def push(self, v): self.stack.append(v)
    def pop(self): return self.stack.pop()

def translate(m, body):
    fi = len(m.imports)  # function index base for own functions
    # find its type via funcs
    return body

def compile_func(m, fidx, name, body):
    # function index fidx: imports first then own funcs
    nimp = len(m.imports)
    ti = m.funcs[fidx - nimp]
    ps, rs = m.types[ti]
    b = body; i = 0
    nloc, i = uleb(b, i)
    nlocals = len(ps)
    loc_groups = []
    for _ in range(nloc):
        cnt, i = uleb(b, i); ty = b[i]; i += 1
        loc_groups.append((cnt, ty))
        nlocals += cnt
    fn = Fn(name, len(ps), nlocals)
    ctrl = []  # (kind, label)
    def newlab():
        fn.nlab += 1; return 'L%d' % fn.nlab
    def push(v): fn.stack.append(v)
    def pop(): return fn.stack.pop()
    def tmp():
        t = fn.tmp(); return t
    end = len(b)
    while i < end:
        op = b[i]; i += 1
        if op == 0x41:  # i32.const
            v, i = sleb(b, i); t = tmp(); fn.emit('%s = %d;' % (t, v)); push(t)
        elif op == 0x42:  # i64.const
            v, i = sleb(b, i); t = tmp(); fn.emit('%s = %d;' % (t, v)); push(t)
        elif op in (0x20, 0x21, 0x22):  # local.get/set/tee
            idx, i = uleb(b, i)
            if op == 0x20: push('l%d' % idx)
            else:
                v = pop(); t = tmp(); fn.emit('%s = %s;' % (t, v)); fn.emit('l%d = %s;' % (idx, t))
                if op == 0x22: push('l%d' % idx)
        elif 0x45 <= op <= 0x4f or 0x6a <= op <= 0x78:
            if op == 0x45:  # eqz
                a = pop(); t = tmp(); fn.emit('%s = (%s == 0);' % (t, a)); push(t); continue
            b2 = pop(); a = pop(); t = tmp()
            ops = {0x46: '==', 0x47: '!=', 0x48: '<', 0x49: '<', 0x4a: '>', 0x4b: '>', 0x4c: '<=', 0x4d: '<=', 0x4e: '>=', 0x4f: '>=',
                   0x6a: '+', 0x6b: '-', 0x6c: '*', 0x6d: '/', 0x6e: '/', 0x6f: '%', 0x71: '&', 0x72: '|', 0x73: '^', 0x74: '<<', 0x75: '>>', 0x76: '>>'}
            if op not in ops: raise SystemExit('unsupported wasm op 0x%x' % op)
            fn.emit('%s = (%s %s %s);' % (t, a, ops[op], b2)); push(t)
        elif op == 0x04:  # if (no result value blocks)
            cond = pop()
            fn.emit('if (%s) {' % cond); ctrl.append(['if'])
        elif op == 0x05:  # else
            fn.emit('} else {')
        elif op == 0x02:  # block
            fn.emit('{'); ctrl.append(['block'])
        elif op == 0x03:  # loop
            fn.emit('while (1) {'); ctrl.append(['loop'])
        elif op == 0x0b:  # end
            if not ctrl: break
            kind = ctrl.pop()[0]
            fn.emit('}')
        elif op == 0x0c:  # br (only to a loop)
            d, i = uleb(b, i)
            if d >= len(ctrl) or ctrl[len(ctrl) - 1 - d][0] != 'loop':
                raise SystemExit('wasm: br to block/if is not supported (only loop)')
            fn.emit('continue;')
        elif op == 0x0d:  # br_if (only to a loop)
            d, i = uleb(b, i); cond = pop()
            if d >= len(ctrl) or ctrl[len(ctrl) - 1 - d][0] != 'loop':
                raise SystemExit('wasm: br_if to block/if is not supported (only loop)')
            fn.emit('if (%s) { continue; }' % cond)
        elif op == 0x10:  # call
            ci, i = uleb(b, i)
            if ci < nimp:
                mod, nm, _ = m.imports[ci]
                a = pop()
                if nm == 'print': fn.emit('print(to_str(%s));' % a)
                else: raise SystemExit('unsupported import call %s.%s' % (mod, nm))
            else:
                ti2 = m.funcs[ci - nimp]; ps2, rs2 = m.types[ti2]
                args = [pop() for _ in ps2][::-1]
                t = tmp(); fn.emit('%s = wf%d(%s);' % (t, ci - nimp, ', '.join(args)))
                if rs2: push(t)
        elif op == 0x23:  # global.get
            gi, i = uleb(b, i); push('gw%d' % gi)
        elif op == 0x24:  # global.set
            gi, i = uleb(b, i); v = pop(); fn.emit('gw%d = %s;' % (gi, v))
        elif op == 0x1b:  # select
            c = pop(); bv = pop(); av = pop(); t = tmp(); fn.emit('%s = (%s ? %s : %s);' % (t, c, av, bv)); push(t)
        elif op in (0x28, 0x2c, 0x2d):  # i32.load / load8_s / load8_u
            _al, i = uleb(b, i); _off, i = uleb(b, i)
            a = pop(); t = tmp(); fn.emit('%s = wmem[(%s / 4) %% 4096];' % (t, a)); push(t)
        elif op in (0x36, 0x3a):  # i32.store / store8
            _al, i = uleb(b, i); _off, i = uleb(b, i)
            v = pop(); a = pop(); fn.emit('wmem[(%s / 4) %% 4096] = %s;' % (a, v))
        elif op == 0x1a: pop()
        elif op == 0x0f:
            if fn.stack: v = pop(); fn.emit('return %s;' % v)
            else: fn.emit('return 0;')
        elif op == 0x00: pass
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
    out = ['/* translated from %s by wasm2a.py */' % src]
    out.append('int wmem[4096];')
    for gi, gv in enumerate(m.globals):
        out.append('int gw%d = %d;' % (gi, gv))
    for k, fn in enumerate(fns):
        ti = m.funcs[k]; ps, rs = m.types[ti]
        loc = ['l%d' % j for j in range(fn.nparams)]
        extra = ['l%d = 0' % j for j in range(fn.nparams, fn.nlocals)]
        temps = ['t%d' % j for j in range(fn.ntemp)]
        args = ', '.join('int l%d' % j for j in range(len(ps)))
        out.append('int wf%d(%s) {' % (k, args))
        if temps: out.append('  int ' + ', '.join(temps) + ';')
        for d in extra: out.append('  int %s;' % d)
        for s in fn.stmts: out.append('  ' + s)
        out.append('  return %d;' % (0 if not rs else 0))
        out.append('}')
    # main wrapper
    entry = None
    for nm, idx in m.exports.items():
        if idx >= nimp:
            entry = (nm, idx - nimp)
            if nm == 'main': break
    out.append('int main() {')
    if entry:
        fk = entry[1]; fn = fns[fk]; ps, rs = m.types[m.funcs[fk]]
        if len(ps) == 0:
            out.append('  int r = wf%d();' % fk)
            out.append('  print("wasm ' + entry[0] + ' = "); print(to_str(r)); print("\\n");')
        else:
            out.append('  print("wasm entry takes args (not supported)");')
    else:
        out.append('  print("no exported function");')
    out.append('  return 0;')
    out.append('}')
    open(outp, 'w').write('\n'.join(out) + '\n')
    print('wasm2a: translated %d function(s) -> %s' % (len(fns), outp))

main()
