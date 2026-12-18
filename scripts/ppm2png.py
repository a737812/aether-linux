#!/usr/bin/env python3
"""Convert a binary PPM (P6) screenshot to PNG using only the standard library."""
import sys, zlib, struct

def main():
    src, dst = sys.argv[1], sys.argv[2]
    data = open(src, "rb").read()
    # parse P6 header tokens
    idx = 0
    toks = []
    while len(toks) < 4:
        while data[idx:idx+1].isspace():
            idx += 1
        if data[idx:idx+1] == b'#':
            while data[idx:idx+1] != b'\n':
                idx += 1
            continue
        start = idx
        while not data[idx:idx+1].isspace():
            idx += 1
        toks.append(data[start:idx])
    idx += 1
    assert toks[0] == b'P6', "not a P6 PPM"
    w, h, maxv = int(toks[1]), int(toks[2]), int(toks[3])
    pix = data[idx:idx + w * h * 3]
    raw = b''.join(b'\x00' + pix[y*w*3:(y+1)*w*3] for y in range(h))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = (b'\x89PNG\r\n\x1a\n'
           + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(raw, 6))
           + chunk(b'IEND', b''))
    open(dst, 'wb').write(png)
    print(f"ppm2png: {src} ({w}x{h}) -> {dst}")

if __name__ == '__main__':
    main()
