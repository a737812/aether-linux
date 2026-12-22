/* aurora-img.h — self-contained inline image decoder for Aether Browser.
 * Decodes BMP (24/32-bit), PPM (P6), PNG (8-bit gray/RGB/RGBA, non-interlaced),
 * GIF (87a/89a first frame: LZW, GCT/LCT, transparency, interlacing)
 * and baseline JPEG (SOF0, 8-bit; gray and YCbCr 4:4:4/4:2:2/4:2:0)
 * into a flat RGB buffer without external libraries (includes a tiny inflate).
 * JPEG support lives in aurora-jpeg.h (included below, after AImg). */
#ifndef AURORA_IMG_H
#define AURORA_IMG_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { int w, h; unsigned char *rgb; } AImg;
static void aimg_free(AImg *im) { if (!im) return; if (im->rgb) free(im->rgb); im->rgb = NULL; im->w = im->h = 0; }

/* Baseline JPEG decoder (own include guard, does not depend on AImg). */
#include "aurora-jpeg.h"

/* ---------------- tiny inflate (raw deflate, RFC 1951) ---------------- */
typedef struct { const unsigned char *src; size_t len, pos; unsigned int buf; int bits; } InBits;
static int in_bits(InBits *b, int n, unsigned int *out) {
    while (b->bits < n) {
        if (b->pos >= b->len) return 0;
        b->buf |= (unsigned int)b->src[b->pos++] << b->bits;
        b->bits += 8;
    }
    *out = b->buf & ((1u << n) - 1u);
    b->buf >>= n; b->bits -= n;
    return 1;
}
typedef struct { int maxb; int cnt[16]; unsigned short sym[320]; } Huf;
static int huf_build(Huf *h, const unsigned char *lens, int n) {
    int offs[16];
    memset(h, 0, sizeof(*h));
    for (int i = 0; i < n; i++) { if (lens[i] > 15) return 0; h->cnt[lens[i]]++; }
    if (h->cnt[0] == n) return 1;
    int left = 1;
    for (int b = 1; b <= 15; b++) { left <<= 1; left -= h->cnt[b]; if (left < 0) return 0; }
    for (int b = 1; b <= 15; b++) { h->maxb = b; if (h->cnt[b]) h->maxb = b; }
    offs[1] = 0;
    for (int b = 1; b < 15; b++) offs[b + 1] = offs[b] + h->cnt[b];
    for (int i = 0; i < n; i++) if (lens[i]) h->sym[offs[lens[i]]++] = (unsigned short)i;
    return 1;
}
static int huf_dec(InBits *b, const Huf *h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= h->maxb; len++) {
        unsigned int bit;
        if (!in_bits(b, 1, &bit)) return -1;
        code |= (int)bit;
        int count = h->cnt[len];
        if (code - first < count) return h->sym[index + (code - first)];
        index += count; first = (first + count) << 1; code <<= 1;
    }
    return -1;
}
typedef struct { unsigned char *d; size_t len, cap; } OutBuf;
static int ob_put(OutBuf *o, unsigned char c) {
    if (o->len >= o->cap) {
        size_t nc = o->cap ? o->cap * 2 : 4096;
        unsigned char *nd = (unsigned char *)realloc(o->d, nc);
        if (!nd) return 0;
        o->d = nd; o->cap = nc;
    }
    o->d[o->len++] = c;
    return 1;
}
static int inflate_raw(const unsigned char *src, size_t len, OutBuf *o) {
    InBits b = { src, len, 0, 0, 0 };
    int final = 0;
    while (!final) {
        unsigned int f, type;
        if (!in_bits(&b, 1, &f) || !in_bits(&b, 2, &type)) return 0;
        final = (int)f;
        if (type == 0) {
            /* stored */
            b.buf = 0; b.bits = 0;
            if (b.pos + 4 > b.len) return 0;
            unsigned int ln = b.src[b.pos] | ((unsigned int)b.src[b.pos + 1] << 8);
            b.pos += 4;
            if (b.pos + ln > b.len) return 0;
            for (unsigned int i = 0; i < ln; i++) if (!ob_put(o, b.src[b.pos++])) return 0;
        } else if (type == 1 || type == 2) {
            static const unsigned short len_base[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
            static const unsigned char len_ext[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
            static const unsigned short dist_base[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
            static const unsigned char dist_ext[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
            Huf lit, dist;
            if (type == 1) {
                unsigned char ll[288], dl[32];
                int i;
                for (i = 0; i <= 143; i++) ll[i] = 8;
                for (; i <= 255; i++) ll[i] = 9;
                for (; i <= 279; i++) ll[i] = 7;
                for (; i <= 287; i++) ll[i] = 8;
                for (i = 0; i < 32; i++) dl[i] = 5;
                if (!huf_build(&lit, ll, 288) || !huf_build(&dist, dl, 32)) return 0;
            } else {
                unsigned int hlit, hdist, hclen;
                if (!in_bits(&b, 5, &hlit) || !in_bits(&b, 5, &hdist) || !in_bits(&b, 4, &hclen)) return 0;
                hlit += 257; hdist += 1; hclen += 4;
                static const unsigned char ord[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
                unsigned char cl[19]; memset(cl, 0, sizeof(cl));
                for (unsigned int i = 0; i < hclen; i++) {
                    unsigned int v;
                    if (!in_bits(&b, 3, &v)) return 0;
                    cl[ord[i]] = (unsigned char)v;
                }
                Huf ch;
                if (!huf_build(&ch, cl, 19)) return 0;
                unsigned char lens[320]; int nl = 0;
                while (nl < (int)(hlit + hdist)) {
                    int s = huf_dec(&b, &ch);
                    if (s < 0) return 0;
                    if (s < 16) lens[nl++] = (unsigned char)s;
                    else {
                        int rep = 0; unsigned char val = 0;
                        if (s == 16) { if (nl == 0 || !in_bits(&b, 2, (unsigned int *)&rep)) return 0; rep += 3; val = lens[nl - 1]; }
                        else if (s == 17) { if (!in_bits(&b, 3, (unsigned int *)&rep)) return 0; rep += 3; }
                        else { if (!in_bits(&b, 7, (unsigned int *)&rep)) return 0; rep += 11; }
                        while (rep-- && nl < (int)(hlit + hdist)) lens[nl++] = val;
                    }
                }
                if (!huf_build(&lit, lens, (int)hlit) || !huf_build(&dist, lens + hlit, (int)hdist)) return 0;
            }
            for (;;) {
                int s = huf_dec(&b, &lit);
                if (s < 0) return 0;
                if (s < 256) { if (!ob_put(o, (unsigned char)s)) return 0; }
                else if (s == 256) break;
                else {
                    int li = s - 257;
                    if (li < 0 || li >= 29) return 0;
                    unsigned int ex = 0;
                    if (len_ext[li] && !in_bits(&b, len_ext[li], &ex)) return 0;
                    int length = len_base[li] + (int)ex;
                    int ds = huf_dec(&b, &dist);
                    if (ds < 0 || ds >= 30) return 0;
                    ex = 0;
                    if (dist_ext[ds] && !in_bits(&b, dist_ext[ds], &ex)) return 0;
                    int dist = dist_base[ds] + (int)ex;
                    if ((size_t)dist > o->len) return 0;
                    for (int i = 0; i < length; i++) {
                        unsigned char c = o->d[o->len - (size_t)dist];
                        if (!ob_put(o, c)) return 0;
                    }
                }
            }
        } else return 0;
    }
    return 1;
}

/* ---------------- decoders ---------------- */
static unsigned int rd16(const unsigned char *p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8); }
static unsigned int rd32(const unsigned char *p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24); }

static int decode_bmp(const unsigned char *d, size_t n, AImg *out) {
    if (n < 54 || d[0] != 'B' || d[1] != 'M') return 0;
    unsigned int off = rd32(d + 10);
    int w = (int)rd32(d + 18), h = (int)rd32(d + 22);
    int bpp = (int)rd16(d + 28);
    unsigned int comp = rd32(d + 30);
    int topdown = 0;
    if (h < 0) { h = -h; topdown = 1; }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return 0;
    if ((bpp != 24 && bpp != 32) || comp != 0) return 0;
    size_t stride = ((size_t)w * (size_t)(bpp / 8) + 3) & ~(size_t)3;
    if (off + stride * (size_t)h > n) return 0;
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * (size_t)h * 3);
    if (!rgb) return 0;
    for (int y = 0; y < h; y++) {
        int sy = topdown ? y : (h - 1 - y);
        const unsigned char *row = d + off + (size_t)sy * stride;
        unsigned char *o = rgb + (size_t)y * (size_t)w * 3;
        for (int x = 0; x < w; x++) {
            o[x * 3 + 0] = row[x * (bpp / 8) + 2];
            o[x * 3 + 1] = row[x * (bpp / 8) + 1];
            o[x * 3 + 2] = row[x * (bpp / 8) + 0];
        }
    }
    out->w = w; out->h = h; out->rgb = rgb;
    return 1;
}

static int decode_ppm(const unsigned char *d, size_t n, AImg *out) {
    if (n < 10 || d[0] != 'P' || d[1] != '6') return 0;
    size_t i = 2;
    int vals[3], vi = 0;
    while (vi < 3 && i < n) {
        while (i < n && (d[i] == ' ' || d[i] == '\n' || d[i] == '\r' || d[i] == '\t')) i++;
        if (i < n && d[i] == '#') { while (i < n && d[i] != '\n') i++; continue; }
        int v = 0, any = 0;
        while (i < n && d[i] >= '0' && d[i] <= '9') { v = v * 10 + (d[i] - '0'); i++; any = 1; }
        if (!any) return 0;
        vals[vi++] = v;
    }
    if (vi < 3 || i >= n) return 0;
    i++; /* single whitespace after maxval */
    int w = vals[0], h = vals[1], maxv = vals[2];
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || maxv <= 0 || maxv > 255) return 0;
    if (i + (size_t)w * (size_t)h * 3 > n) return 0;
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * (size_t)h * 3);
    if (!rgb) return 0;
    memcpy(rgb, d + i, (size_t)w * (size_t)h * 3);
    if (maxv != 255) {
        size_t tot = (size_t)w * (size_t)h * 3;
        for (size_t k = 0; k < tot; k++) rgb[k] = (unsigned char)(rgb[k] * 255 / maxv);
    }
    out->w = w; out->h = h; out->rgb = rgb;
    return 1;
}

static int paeth(int a, int b, int c) {
    int p = a + b - c, pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}
static int decode_png(const unsigned char *d, size_t n, AImg *out) {
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (n < 33 || memcmp(d, sig, 8) != 0) return 0;
    int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
    OutBuf idat; memset(&idat, 0, sizeof(idat));
    size_t p = 8;
    while (p + 8 <= n) {
        unsigned int cl = (unsigned int)((d[p] << 24) | (d[p + 1] << 16) | (d[p + 2] << 8) | d[p + 3]);
        const unsigned char *type = d + p + 4;
        const unsigned char *cd = d + p + 8;
        if (p + 12 + cl > n) break;
        if (memcmp(type, "IHDR", 4) == 0 && cl >= 13) {
            w = (int)((cd[0] << 24) | (cd[1] << 16) | (cd[2] << 8) | cd[3]);
            h = (int)((cd[4] << 24) | (cd[5] << 16) | (cd[6] << 8) | cd[7]);
            depth = cd[8]; ctype = cd[9]; interlace = cd[12];
        } else if (memcmp(type, "IDAT", 4) == 0) {
            for (unsigned int k = 0; k < cl; k++) if (!ob_put(&idat, cd[k])) { free(idat.d); return 0; }
        } else if (memcmp(type, "IEND", 4) == 0) break;
        p += 12 + cl;
    }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || depth != 8 || interlace != 0) { free(idat.d); return 0; }
    int ch;
    if (ctype == 0) ch = 1; else if (ctype == 2) ch = 3; else if (ctype == 4) ch = 2; else if (ctype == 6) ch = 4; else { free(idat.d); return 0; }
    /* skip zlib header */
    if (idat.len < 6) { free(idat.d); return 0; }
    OutBuf raw; memset(&raw, 0, sizeof(raw));
    if (!inflate_raw(idat.d + 2, idat.len - 6, &raw)) { free(idat.d); free(raw.d); return 0; }
    free(idat.d);
    size_t stride = (size_t)w * (size_t)ch;
    if (raw.len < (stride + 1) * (size_t)h) { free(raw.d); return 0; }
    unsigned char *cur = (unsigned char *)malloc(stride);
    unsigned char *prev = (unsigned char *)calloc(stride, 1);
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * (size_t)h * 3);
    if (!cur || !prev || !rgb) { free(cur); free(prev); free(rgb); free(raw.d); return 0; }
    const unsigned char *rp = raw.d;
    for (int y = 0; y < h; y++) {
        int f = rp[0]; rp++;
        for (size_t x = 0; x < stride; x++) {
            int a = x >= (size_t)ch ? cur[x - ch] : 0;
            int b = prev[x];
            int c = x >= (size_t)ch ? prev[x - ch] : 0;
            int v = rp[x];
            if (f == 1) v += a; else if (f == 2) v += b; else if (f == 3) v += (a + b) / 2; else if (f == 4) v += paeth(a, b, c);
            cur[x] = (unsigned char)v;
        }
        rp += stride;
        unsigned char *o = rgb + (size_t)y * (size_t)w * 3;
        for (int x = 0; x < w; x++) {
            const unsigned char *s = cur + (size_t)x * (size_t)ch;
            if (ch == 1) { o[x*3] = o[x*3+1] = o[x*3+2] = s[0]; }
            else if (ch == 2) { o[x*3] = o[x*3+1] = o[x*3+2] = s[0]; }
            else { o[x*3] = s[0]; o[x*3+1] = s[1]; o[x*3+2] = s[2]; }
        }
        memcpy(prev, cur, stride);
    }
    free(cur); free(prev); free(raw.d);
    out->w = w; out->h = h; out->rgb = rgb;
    return 1;
}

/* ---------------- GIF87a/89a (first frame: in-3..12-bit LZW, GCT/LCT, transparency,
 * interlacing) ---------------- */
static int gif_lzw(const unsigned char *in, size_t inlen, int min_code,
                   unsigned char *out, size_t outcap, size_t *outlen) {
    if (min_code < 2 || min_code > 12) return 0;
    int clear = 1 << min_code, eoi = clear + 1;
    int code_size = min_code + 1, next = eoi + 1;
    static int prefix[4096];
    static unsigned char suffix[4096];
    static unsigned char stack[4096];
    for (int i = 0; i < clear && i < 4096; i++) { prefix[i] = -1; suffix[i] = (unsigned char)i; }
    int prev = -1;
    unsigned char fc = 0;
    size_t o = 0, bitpos = 0;
    while (o < outcap) {
        int code = 0;
        for (int b = 0; b < code_size; b++) {
            if ((bitpos >> 3) >= inlen) { *outlen = o; return 1; }
            code |= ((in[bitpos >> 3] >> (bitpos & 7)) & 1) << b;
            bitpos++;
        }
        if (code == clear) { code_size = min_code + 1; next = eoi + 1; prev = -1; continue; }
        if (code == eoi) break;
        int in_code = code;
        int sp = 0;
        if (code >= next) {
            if (prev < 0) break;
            stack[sp++] = fc;
            code = prev;
        }
        while (code >= 0 && sp < 4096) {
            stack[sp++] = suffix[code];
            code = prefix[code];
        }
        if (sp == 0) break;
        fc = stack[sp - 1];
        while (sp > 0) {
            unsigned char ch = stack[--sp];
            if (o < outcap) out[o++] = ch;
        }
        if (prev >= 0 && next < 4096) {
            prefix[next] = prev;
            suffix[next] = fc;
            next++;
            if (next == (1 << code_size) && code_size < 12) code_size++;
        }
        prev = in_code;
    }
    *outlen = o;
    return 1;
}
static int decode_gif(const unsigned char *d, size_t n, AImg *out) {
    if (n < 13 || memcmp(d, "GIF8", 4) != 0) return 0;
    int sw = d[6] | (d[7] << 8), sh = d[8] | (d[9] << 8);
    if (sw <= 0 || sh <= 0 || sw > 4096 || sh > 4096) return 0;
    int packed = d[10];
    int gct = (packed & 0x80) ? (1 << ((packed & 7) + 1)) : 0;
    size_t pos = 13;
    const unsigned char *pal = NULL;
    int npal = 0;
    if (gct) {
        if (pos + (size_t)gct * 3 > n) return 0;
        pal = d + pos; npal = gct; pos += (size_t)gct * 3;
    }
    unsigned char *rgb = (unsigned char *)malloc((size_t)sw * (size_t)sh * 3);
    if (!rgb) return 0;
    memset(rgb, 0, (size_t)sw * (size_t)sh * 3);
    if (pal && npal > 0) {
        int bi = d[11];
        if (bi >= npal) bi = 0;
        for (int i = 0; i < sw * sh; i++) {
            rgb[i * 3] = pal[bi * 3]; rgb[i * 3 + 1] = pal[bi * 3 + 1]; rgb[i * 3 + 2] = pal[bi * 3 + 2];
        }
    }
    int transparent = -1;
    int ok = 0;
    while (pos < n) {
        unsigned char b = d[pos++];
        if (b == 0x3B) break;
        if (b == 0x21) {
            if (pos >= n) break;
            unsigned char label = d[pos++];
            if (label == 0xF9 && pos + 5 < n) {
                int sz = d[pos];
                if (sz >= 4) {
                    unsigned char flags = d[pos + 1];
                    transparent = (flags & 1) ? d[pos + 4] : -1;
                }
            }
            while (pos < n) {
                int l = d[pos++];
                if (l == 0) break;
                pos += (size_t)l;
                if (pos > n) break;
            }
            continue;
        }
        if (b != 0x2C) break;
        if (pos + 9 > n) break;
        int ix = d[pos] | (d[pos + 1] << 8), iy = d[pos + 2] | (d[pos + 3] << 8);
        int iw = d[pos + 4] | (d[pos + 5] << 8), ih = d[pos + 6] | (d[pos + 7] << 8);
        int ipacked = d[pos + 8];
        pos += 9;
        const unsigned char *cpal = pal;
        int cnp = npal;
        if (ipacked & 0x80) {
            int lct = 1 << ((ipacked & 7) + 1);
            if (pos + (size_t)lct * 3 > n) break;
            cpal = d + pos; cnp = lct; pos += (size_t)lct * 3;
        }
        int interlace = (ipacked & 0x40) != 0;
        if (iw <= 0 || ih <= 0 || iw > 4096 || ih > 4096 || pos >= n) break;
        int minc = d[pos++];
        if (minc < 2 || minc > 11) break;
        unsigned char *data = NULL;
        size_t dlen = 0, dcap = 0;
        while (pos < n) {
            int l = d[pos++];
            if (l == 0) break;
            if (pos + (size_t)l > n) l = (int)(n - pos);
            if (l <= 0) break;
            if (dlen + (size_t)l > dcap) {
                size_t nc = dcap ? dcap * 2 : 1024;
                while (nc < dlen + (size_t)l) nc *= 2;
                unsigned char *nd = (unsigned char *)realloc(data, nc);
                if (!nd) break;
                data = nd; dcap = nc;
            }
            memcpy(data + dlen, d + pos, (size_t)l);
            dlen += (size_t)l;
            pos += (size_t)l;
        }
        if (!data) break;
        size_t need = (size_t)iw * (size_t)ih;
        unsigned char *idx = (unsigned char *)malloc(need);
        size_t got = 0;
        if (idx && gif_lzw(data, dlen, minc, idx, need, &got)) {
            if (!cpal || cnp <= 0) cpal = pal;
            if (cpal && cnp > 0) {
                static const int st[4] = { 0, 4, 2, 1 };
                static const int sp2[4] = { 8, 8, 4, 2 };
                int src_row = 0;
                int npass = interlace ? 4 : 1;
                for (int p2 = 0; p2 < npass; p2++) {
                    int y0 = interlace ? st[p2] : 0, ystep = interlace ? sp2[p2] : 1;
                    for (int y = y0; y < ih; y += ystep) {
                        if (src_row >= ih) break;
                        int dy = iy + y;
                        const unsigned char *rowp = idx + (size_t)src_row * (size_t)iw;
                        src_row++;
                        if (dy < 0 || dy >= sh) continue;
                        for (int x = 0; x < iw; x++) {
                            int dx = ix + x;
                            if (dx < 0 || dx >= sw) continue;
                            int ci = rowp[x];
                            if (ci == transparent || ci >= cnp) continue;
                            unsigned char *dst = rgb + ((size_t)dy * (size_t)sw + (size_t)dx) * 3;
                            dst[0] = cpal[ci * 3]; dst[1] = cpal[ci * 3 + 1]; dst[2] = cpal[ci * 3 + 2];
                        }
                    }
                }
            }
            ok = 1;
        }
        free(idx);
        free(data);
        if (ok) break;   /* first frame */
    }
    if (!ok) { free(rgb); return 0; }
    out->w = sw; out->h = sh; out->rgb = rgb;
    return 1;
}

static int aimg_decode(const unsigned char *d, size_t n, AImg *out) {
    memset(out, 0, sizeof(*out));
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return decode_bmp(d, n, out);
    if (n >= 2 && d[0] == 'P' && d[1] == '6') return decode_ppm(d, n, out);
    if (n >= 8 && d[0] == 137 && d[1] == 'P') return decode_png(d, n, out);
    if (n >= 6 && memcmp(d, "GIF8", 4) == 0) return decode_gif(d, n, out);
    if (n >= 3 && d[0] == 0xFF && d[1] == 0xD8) {
        unsigned char *rgb = NULL; int w = 0, h = 0;
        if (!jpeg_decode_rgb(d, n, &rgb, &w, &h)) return 0;
        out->w = w; out->h = h; out->rgb = rgb;
        return 1;
    }
    return 0;
}
static int aimg_load_file(const char *path, AImg *out) {
    memset(out, 0, sizeof(*out));
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16 * 1024 * 1024) { fclose(f); return 0; }
    unsigned char *buf = (unsigned char *)malloc((size_t)sz);
    if (!buf) { fclose(f); return 0; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    int ok = aimg_decode(buf, rd, out);
    free(buf);
    return ok;
}
#endif
