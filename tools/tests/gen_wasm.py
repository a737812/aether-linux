#!/usr/bin/env python3
"""Generate extra WASM test modules for wasm2a.py (no external wabt needed)."""
import os, sys

def u(n):
    out = bytearray()
    while True:
        b = n & 0x7f; n >>= 7
        if n: out.append(b | 0x80)
        else: out.append(b); break
    return bytes(out)
def s(n):
    out = bytearray()
    more = True
    while more:
        b = n & 0x7f; n >>= 7
        if (n == 0 and not (b & 0x40)) or (n == -1 and (b & 0x40)):
            more = False
        else:
            b |= 0x80
        out.append(b)
    return bytes(out)
def vec(items): return u(len(items)) + b''.join(items)
def sec(sid, payload): return bytes([sid]) + u(len(payload)) + payload
def name(st): return u(len(st)) + st.encode()

def module(func_types, imports, funcs, bodies, exports, memories=None, globals_=None, data=None):
    out = bytearray(b'\0asm\x01\0\0\0')
    ts = []
    for ps, rs in func_types:
        ts.append(b'\x60' + vec([bytes([p]) for p in ps]) + vec([bytes([r]) for r in rs]))
    out += sec(1, vec(ts))
    if imports:
        imps = []
        for mod, nm, ti in imports:
            imps.append(name(mod) + name(nm) + b'\x00' + u(ti))
        out += sec(2, vec(imps))
    out += sec(3, vec([u(t) for t in funcs]))
    if memories is not None:
        out += sec(5, vec([b'\x00' + u(memories)]))
    if globals_:
        gs = []
        for ty, val in globals_:
            op = 0x41 if ty == I32 else 0x42
            gs.append(bytes([ty, 0x01, op]) + s(val) + b'\x0b')
        out += sec(6, vec(gs))
    if exports:
        ex = []
        for nm, kind, idx in exports:
            ex.append(name(nm) + bytes([kind]) + u(idx))
        out += sec(7, vec(ex))
    bs = []
    for body in bodies:
        bs.append(u(len(body)) + body)
    out += sec(10, vec(bs))
    if data:
        ds = [b'\x00\x41' + s(off) + b'\x0b' + u(len(bs_)) + bs_ for off, bs_ in data]
        out += sec(11, vec(ds))
    return bytes(out)

I32, I64 = 0x7f, 0x7e
def locals_decl(groups):
    return vec([u(c) + bytes([t]) for c, t in groups])

def build_mem_ops():
    types = [([I32], []), ([], [I32])]
    imports = [('env', 'print', 0)]
    # func0: store/load memory + print values, return final load
    b0 = locals_decl([]) + bytes([
        0x41]) + s(0) + bytes([0x41]) + s(0x12345678) + bytes([0x36, 0x02, 0x00,
        0x41]) + s(0) + bytes([0x28, 0x02, 0x00, 0x10, 0x00,
        0x41]) + s(16) + bytes([0x2d, 0x00, 0x00, 0x10, 0x00,
        0x41]) + s(17) + bytes([0x2c, 0x00, 0x00, 0x10, 0x00,
        0x41]) + s(0) + bytes([0x2f, 0x01, 0x00, 0x10, 0x00,
        0x41]) + s(4) + bytes([0x41]) + s(100) + bytes([0x3a, 0x00, 0x00,
        0x41]) + s(4) + bytes([0x2d, 0x00, 0x00, 0x10, 0x00,
        0x41]) + s(0) + bytes([0x28, 0x02, 0x00, 0x0b])
    # func1: locals i (l0), s (l1); block { loop { if (i >= 11) br 1; s += i; i += 1; br 0 } } return s
    b1 = locals_decl([(2, I32)]) + bytes([
        0x02, 0x40,
        0x03, 0x40,
        0x20, 0, 0x41]) + s(11) + bytes([0x4e, 0x0d, 0x01,
        0x20, 1, 0x20, 0, 0x6a, 0x21, 1,
        0x20, 0, 0x41]) + s(1) + bytes([0x6a, 0x21, 0,
        0x0c, 0x00,
        0x0b,
        0x0b,
        0x20, 1, 0x0b])
    return module(types, imports, [1, 1], [b0, b1], [('main', 0, 2)], memories=1,
                  data=[(16, b'AB')])

def build_globals():
    types = [([], [I32]), ([I32], [])]
    imports = [('env', 'print', 1)]
    code = locals_decl([(4, I32)]) + bytes([
        0x23, 0, 0x10, 0,
        0x23, 0, 0x41]) + s(5) + bytes([0x6a, 0x24, 0, 0x23, 0, 0x10, 0,
        0x41]) + s(1) + bytes([0x41]) + s(7) + bytes([0x41]) + s(9) + bytes([0x1b, 0x10, 0,
        0x41]) + s(1) + bytes([0x41]) + s(6) + bytes([0x74, 0x41]) + s(3) + bytes([0x72, 0x10, 0,
        0x41]) + s(12) + bytes([0x41]) + s(10) + bytes([0x73, 0x41]) + s(0) + bytes([0x71, 0x10, 0,
        0x23, 1, 0x42]) + s(2) + bytes([0x88, 0x24, 1, 0x23, 1, 0x10, 0,
        0x23, 0, 0x0b])
    return module(types, imports, [0], [code], [('main', 0, 1)], memories=1,
                  globals_=[(I32, 10), (I64, 1000)])

def build_if():
    types = [([], [I32])]
    code = locals_decl([(1, I32)]) + bytes([
        0x41]) + s(5) + bytes([0x41]) + s(3) + bytes([0x4a, 0x04, 0x40,
        0x41]) + s(100) + bytes([0x21, 0, 0x05,
        0x41]) + s(200) + bytes([0x21, 0,
        0x0b, 0x20, 0,
        0x41]) + s(1) + bytes([0x04, 0x40, 0x41]) + s(0x2a) + bytes([0x0f, 0x0b,
        0x20, 0, 0x0b])
    return module(types, [], [0], [code], [('main', 0, 0)], memories=1)

def main():
    outdir = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    for nm, fn in [('mem_ops', build_mem_ops), ('globals_ops', build_globals), ('if_else', build_if)]:
        p = os.path.join(outdir, nm + '.wasm')
        open(p, 'wb').write(fn())
        print('wrote', p)

if __name__ == '__main__':
    main()
