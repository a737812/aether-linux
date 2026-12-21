/* aurora-jpeg.h — self-contained baseline JPEG decoder for Aether Browser.
 *
 * Header-only, pure C (libc only, no libm, no external libraries, no big
 * static buffers — all working memory is malloc'd per decode call).
 * Independent of aurora-img.h / AImg: it has its own include guard and can be
 * included before or after the AImg type.
 *
 * Supported:
 *   - SOF0 baseline sequential, 8-bit precision
 *   - 1 component (grayscale) and 3 components (YCbCr) with sampling factors
 *     h/v in 1..2 (4:4:4, 4:2:2, 4:2:0, 4:4:0, ...)
 *   - APPn / COM / DNL segments skipped
 *   - DQT (8 and 16 bit tables), DHT (DC and AC), DRI + RSTn restart markers
 *   - multiple SOS scans (multi-scan sequential, e.g. one scan per component)
 *   - dequantization + 8x8 float IDCT, chroma upsampling (triangle / "fancy",
 *     identical weights to libjpeg's), YCbCr -> RGB with clamping
 *
 * Not supported (decoder returns failure):
 *   - progressive (SOF2), arithmetic coding, lossless (SOF3),
 *     hierarchical (DHP/EXP)
 *   - 12-bit precision, 2 or 4 component images (CMYK/YCCK)
 *   - non-baseline scan parameters (Ss/Se/Ah/Al != 0/63/0/0)
 *
 * Public entry point:
 *   static int jpeg_decode_rgb(const unsigned char *d, size_t n,
 *                              unsigned char **out_rgb, int *out_w, int *out_h);
 * Returns 1 on success and hands a malloc'd tightly packed RGB24 buffer
 * (w*h*3 bytes) back through out_rgb. Returns 0 on any failure; nothing is
 * leaked and *out_rgb is left NULL.
 */
#ifndef AURORA_JPEG_H
#define AURORA_JPEG_H
#include <stdlib.h>
#include <string.h>

#define JP_MAX_DIM 4096                            /* max width / height */
#define JP_MAX_COMP 4                              /* max components in a frame */
#define JP_MAX_PLANE_TOTAL (96u * 1024u * 1024u)   /* cap on decoded plane memory */

/* zigzag scan index -> natural (row major) coefficient index */
static const unsigned char jp_zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* jp_cos[u][x] = C(u)/2 * cos((2x+1)*u*pi/16), applied twice (rows, cols)
 * gives the exact 2D IDCT scaling of 1/4*C(u)*C(v). */
static const float jp_cos[8][8] = {
    { 0.3535534f, 0.3535534f, 0.3535534f, 0.3535534f, 0.3535534f, 0.3535534f, 0.3535534f, 0.3535534f },
    { 0.4903926f, 0.4157348f, 0.2777851f, 0.0975452f, -0.0975452f, -0.2777851f, -0.4157348f, -0.4903926f },
    { 0.4619398f, 0.1913417f, -0.1913417f, -0.4619398f, -0.4619398f, -0.1913417f, 0.1913417f, 0.4619398f },
    { 0.4157348f, -0.0975452f, -0.4903926f, -0.2777851f, 0.2777851f, 0.4903926f, 0.0975452f, -0.4157348f },
    { 0.3535534f, -0.3535534f, -0.3535534f, 0.3535534f, 0.3535534f, -0.3535534f, -0.3535534f, 0.3535534f },
    { 0.2777851f, -0.4903926f, 0.0975452f, 0.4157348f, -0.4157348f, -0.0975452f, 0.4903926f, -0.2777851f },
    { 0.1913417f, -0.4619398f, 0.4619398f, -0.1913417f, -0.1913417f, 0.4619398f, -0.4619398f, 0.1913417f },
    { 0.0975452f, -0.2777851f, 0.4157348f, -0.4903926f, 0.4903926f, -0.4157348f, 0.2777851f, -0.0975452f }
};

/* ---------------- bit reader over an entropy coded segment ---------------- */
typedef struct {
    const unsigned char *d;
    size_t n, pos;
    unsigned int buf;
    int bits;
    int err;   /* sticky: a bit was needed past the end of the entropy segment */
} JpBits;

/* Next entropy coded byte, undoing 0xFF00 byte stuffing. Returns -1 (and leaves
 * *pos on the 0xFF of the terminating marker) when a marker or EOF is reached. */
static int jp_next_byte(JpBits *b) {
    while (b->pos < b->n) {
        unsigned char c = b->d[b->pos++];
        if (c != 0xFF) return (int)c;
        while (b->pos < b->n && b->d[b->pos] == 0xFF) b->pos++;   /* fill bytes */
        if (b->pos >= b->n) break;
        if (b->d[b->pos] == 0x00) { b->pos++; return 0xFF; }       /* stuffed 0xFF */
        b->pos--;   /* real marker: rewind so d[pos] == 0xFF */
        break;
    }
    return -1;
}
static int jp_bit(JpBits *b) {
    if (b->bits == 0) {
        int c = b->err ? -1 : jp_next_byte(b);
        if (c < 0) { b->err = 1; c = 0; }
        b->buf = (unsigned int)c;
        b->bits = 8;
    }
    b->bits--;
    return (int)((b->buf >> b->bits) & 1u);
}
static int jp_bits(JpBits *b, int n) {
    int v = 0;
    while (n-- > 0) v = (v << 1) | jp_bit(b);
    return v;
}
/* First byte >= *pos that starts a marker (skipping stuffed 0xFF00). */
static int jp_sync_marker(const unsigned char *d, size_t n, size_t *pos) {
    size_t p = *pos;
    while (p + 1 < n) {
        if (d[p] == 0xFF) {
            unsigned char c = d[p + 1];
            if (c == 0xFF) { p++; continue; }
            if (c == 0x00) { p += 2; continue; }
            *pos = p;
            return (int)c;
        }
        p++;
    }
    *pos = n;
    return -1;
}

/* ---------------- huffman tables (ITU T.81 F.2.2.3) ---------------- */
typedef struct {
    int maxcode[17];
    int valoff[17];
    int nvals;
    unsigned char vals[256];
} JpHuf;

static int jp_huf_build(JpHuf *h, const unsigned char *counts, const unsigned char *vals, int nvals) {
    int p = 0, code = 0, total = 0;
    if (nvals < 0 || nvals > 256) return 0;
    for (int l = 1; l <= 16; l++) {
        total += (int)counts[l];
        h->maxcode[l] = -1;
        h->valoff[l] = 0;
    }
    if (total > 256 || total > nvals) return 0;
    for (int l = 1; l <= 16; l++) {
        if (counts[l]) {
            if (code + (int)counts[l] > (1 << l)) return 0;   /* over-subscribed */
            h->valoff[l] = p - code;
            p += (int)counts[l];
            code += (int)counts[l];
            h->maxcode[l] = code - 1;
        }
        code <<= 1;
    }
    memcpy(h->vals, vals, (size_t)total);
    h->nvals = total;
    return 1;
}
static int jp_huf_dec(JpBits *b, const JpHuf *h) {
    int code = jp_bit(b), l = 1;
    while (l <= 16 && code > h->maxcode[l]) { code = (code << 1) | jp_bit(b); l++; }
    if (l > 16) return -1;
    int idx = h->valoff[l] + code;
    if (idx < 0 || idx >= h->nvals) return -1;
    return (int)h->vals[idx];
}

/* ---------------- decoder state ---------------- */
typedef struct {
    int id, h, v, tq, td, ta;
    int dc_pred;
    int cw, ch;            /* component sample dims (real, unpadded) */
    int pw, ph;            /* plane dims (MCU padded, multiple of 8) */
    unsigned char *plane;
} JpComp;

typedef struct {
    int w, h, ncomp;
    int hmax, vmax;
    int mcus_x, mcus_y;
    int restart_interval;
    int q[4][64];             /* quant tables, stored in zigzag order */
    int qvalid[4];
    JpHuf dc[4], ac[4];
    int dcok[4], acok[4];
    JpComp comp[JP_MAX_COMP];
    int sof_seen;
    int planes_ok;
} JpDec;

static void jp_free_planes(JpDec *J) {
    for (int i = 0; i < JP_MAX_COMP; i++) {
        if (J->comp[i].plane) { free(J->comp[i].plane); J->comp[i].plane = NULL; }
    }
    J->planes_ok = 0;
}

/* ---------------- 8x8 IDCT ---------------- */
static void jp_idct8(const int *blk, unsigned char *dst, int stride) {
    float tmp[64];
    for (int y = 0; y < 8; y++) {
        const int *r = blk + y * 8;
        for (int x = 0; x < 8; x++) {
            float s = 0.0f;
            for (int u = 0; u < 8; u++) s += (float)r[u] * jp_cos[u][x];
            tmp[y * 8 + x] = s;
        }
    }
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            float s = 0.0f;
            for (int v = 0; v < 8; v++) s += tmp[v * 8 + x] * jp_cos[v][y];
            int val = (int)(s + 128.5f);
            if (val < 0) val = 0;
            if (val > 255) val = 255;
            dst[y * stride + x] = (unsigned char)val;
        }
    }
}

/* ---------------- header segment parsers ---------------- */
static int jp_parse_dqt(JpDec *J, const unsigned char *pl, int plen) {
    int i = 0;
    while (i < plen) {
        int pq = pl[i] >> 4, tq = pl[i] & 15;
        i++;
        if (pq > 1 || tq > 3) return 0;
        int need = pq ? 128 : 64;
        if (i + need > plen) return 0;
        for (int k = 0; k < 64; k++) {
            int v = pq ? ((pl[i + k * 2] << 8) | pl[i + k * 2 + 1]) : (int)pl[i + k];
            J->q[tq][k] = v;
        }
        J->qvalid[tq] = 1;
        i += need;
    }
    return 1;
}
static int jp_parse_dht(JpDec *J, const unsigned char *pl, int plen) {
    int i = 0;
    while (i < plen) {
        if (i + 17 > plen) return 0;
        int tc = pl[i] >> 4, th = pl[i] & 15;
        i++;
        if (tc > 1 || th > 3) return 0;
        unsigned char cnt[17];
        cnt[0] = 0;
        memcpy(cnt + 1, pl + i, 16);
        i += 16;
        int total = 0;
        for (int l = 1; l <= 16; l++) total += (int)cnt[l];
        if (total > 256 || i + total > plen) return 0;
        if (!jp_huf_build(tc ? &J->ac[th] : &J->dc[th], cnt, pl + i, total)) return 0;
        if (tc) J->acok[th] = 1; else J->dcok[th] = 1;
        i += total;
    }
    return 1;
}
static int jp_setup(JpDec *J) {
    if (J->w <= 0 || J->h <= 0 || J->w > JP_MAX_DIM || J->h > JP_MAX_DIM) return 0;
    if (J->hmax < 1 || J->vmax < 1 || J->hmax > 2 || J->vmax > 2) return 0;
    long mx = (J->w + 8 * J->hmax - 1) / (8 * J->hmax);
    long my = (J->h + 8 * J->vmax - 1) / (8 * J->vmax);
    if (mx <= 0 || my <= 0 || mx > JP_MAX_DIM || my > JP_MAX_DIM) return 0;
    J->mcus_x = (int)mx; J->mcus_y = (int)my;
    size_t total = 0;
    for (int i = 0; i < J->ncomp; i++) {
        JpComp *c = &J->comp[i];
        c->cw = (J->w * c->h + J->hmax - 1) / J->hmax;
        c->ch = (J->h * c->v + J->vmax - 1) / J->vmax;
        c->pw = J->mcus_x * c->h * 8;
        c->ph = J->mcus_y * c->v * 8;
        if (c->cw < 1 || c->ch < 1 || c->pw < c->cw || c->ph < c->ch) return 0;
        size_t bytes = (size_t)c->pw * (size_t)c->ph;
        if (bytes > JP_MAX_PLANE_TOTAL) return 0;
        total += bytes;
        if (total > JP_MAX_PLANE_TOTAL) return 0;
    }
    for (int i = 0; i < J->ncomp; i++) {
        JpComp *c = &J->comp[i];
        c->plane = (unsigned char *)calloc((size_t)c->pw * (size_t)c->ph, 1);
        if (!c->plane) { jp_free_planes(J); return 0; }
    }
    J->planes_ok = 1;
    return 1;
}
static int jp_parse_sof(JpDec *J, const unsigned char *pl, int plen) {
    if (J->sof_seen) return 0;
    if (plen < 6) return 0;
    int prec = pl[0];
    int h = (pl[1] << 8) | pl[2];
    int w = (pl[3] << 8) | pl[4];
    int nc = pl[5];
    if (prec != 8) return 0;                       /* only 8-bit */
    if (nc != 1 && nc != 3) return 0;              /* 2/4 component (CMYK) rejected */
    if (plen < 6 + nc * 3) return 0;
    if (w <= 0 || h <= 0 || w > JP_MAX_DIM || h > JP_MAX_DIM) return 0;
    J->w = w; J->h = h; J->ncomp = nc;
    J->hmax = 1; J->vmax = 1;
    for (int i = 0; i < nc; i++) {
        const unsigned char *p = pl + 6 + i * 3;
        JpComp *c = &J->comp[i];
        c->id = p[0];
        c->h = p[1] >> 4;
        c->v = p[1] & 15;
        c->tq = p[2];
        if (c->h < 1 || c->h > 2 || c->v < 1 || c->v > 2) return 0;
        if (c->tq > 3) return 0;
        if (c->h > J->hmax) J->hmax = c->h;
        if (c->v > J->vmax) J->vmax = c->v;
        c->td = -1; c->ta = -1; c->dc_pred = 0;
        c->plane = NULL;
    }
    J->sof_seen = 1;
    return jp_setup(J);
}
static int jp_parse_sos(JpDec *J, const unsigned char *pl, int plen, int *scomp, int *ns_out) {
    if (plen < 1) return 0;
    int ns = pl[0];
    if (ns < 1 || ns > 4 || ns > J->ncomp) return 0;
    if (plen < 1 + ns * 2 + 3) return 0;
    for (int i = 0; i < ns; i++) {
        int cs = pl[1 + i * 2];
        int tdta = pl[2 + i * 2];
        int idx = -1;
        for (int k = 0; k < J->ncomp; k++) if (J->comp[k].id == cs) { idx = k; break; }
        if (idx < 0) return 0;
        for (int k = 0; k < i; k++) if (scomp[k] == idx) return 0;
        scomp[i] = idx;
        J->comp[idx].td = (tdta >> 4) & 15;
        J->comp[idx].ta = tdta & 15;
        if (J->comp[idx].td > 3 || J->comp[idx].ta > 3) return 0;
    }
    const unsigned char *t = pl + 1 + ns * 2;
    if (t[0] != 0 || t[1] != 63 || t[2] != 0) return 0;   /* baseline sequential only */
    *ns_out = ns;
    return 1;
}

/* ---------------- entropy decoding ---------------- */
static int jp_decode_block(JpBits *b, JpDec *J, JpComp *c, unsigned char *dst, int stride) {
    int blk[64];
    if (c->tq < 0 || c->tq > 3 || !J->qvalid[c->tq]) return 0;
    if (c->td < 0 || c->td > 3 || !J->dcok[c->td]) return 0;
    if (c->ta < 0 || c->ta > 3 || !J->acok[c->ta]) return 0;
    const int *qt = J->q[c->tq];
    memset(blk, 0, sizeof(blk));

    int s = jp_huf_dec(b, &J->dc[c->td]);
    if (s < 0 || s > 15) return 0;
    int diff = 0;
    if (s) {
        diff = jp_bits(b, s);
        if (diff < (1 << (s - 1))) diff -= (1 << s) - 1;
    }
    c->dc_pred += diff;
    if (c->dc_pred < -(1 << 24) || c->dc_pred > (1 << 24)) return 0;
    long long dv = (long long)c->dc_pred * (long long)qt[0];
    if (dv > 1000000) dv = 1000000;
    if (dv < -1000000) dv = -1000000;
    blk[0] = (int)dv;

    int k = 1;
    while (k < 64) {
        int rs = jp_huf_dec(b, &J->ac[c->ta]);
        if (rs < 0) return 0;
        int r = rs >> 4, s2 = rs & 15;
        if (s2 == 0) {
            if (r != 15) break;          /* EOB */
            k += 16;                     /* ZRL */
            continue;
        }
        k += r;
        if (k > 63) return 0;
        int v = jp_bits(b, s2);
        if (v < (1 << (s2 - 1))) v -= (1 << s2) - 1;
        long long cv = (long long)v * (long long)qt[k];
        if (cv > 1000000) cv = 1000000;
        if (cv < -1000000) cv = -1000000;
        blk[jp_zigzag[k]] = (int)cv;
        k++;
    }
    if (b->err) return 0;
    jp_idct8(blk, dst, stride);
    return 1;
}

/* Decode one scan. *ppos is the offset of the first entropy coded byte on
 * entry and is updated to the offset of the marker that ends the scan. */
static int jp_decode_scan(JpDec *J, const unsigned char *d, size_t n, size_t start,
                          const int *scomp, int ns, size_t *ppos) {
    JpBits b;
    memset(&b, 0, sizeof(b));
    b.d = d; b.n = n; b.pos = start;
    int ri = J->restart_interval;

    int mcus_x, mcus_y;
    if (ns == 1) {
        JpComp *c = &J->comp[scomp[0]];
        mcus_x = (c->cw + 7) / 8;
        mcus_y = (c->ch + 7) / 8;
    } else {
        mcus_x = J->mcus_x;
        mcus_y = J->mcus_y;
    }
    if (mcus_x <= 0 || mcus_y <= 0) return 0;
    long total = (long)mcus_x * (long)mcus_y;
    if (total <= 0 || total > 64L * 1024L * 1024L) return 0;

    /* DC predictors restart at 0 at the beginning of every scan */
    for (int k = 0; k < J->ncomp; k++) J->comp[k].dc_pred = 0;

    int rst_next = 0;
    for (long i = 0; i < total; i++) {
        if (ri > 0 && i > 0 && (i % ri) == 0) {
            b.bits = 0;
            size_t mp = b.pos;
            int mk = jp_sync_marker(d, n, &mp);
            if (mk < 0xD0 || mk > 0xD7) return 0;      /* expected a RSTn */
            if ((mk & 7) != rst_next) return 0;
            rst_next = (rst_next + 1) & 7;
            b.pos = mp + 2;
            b.err = 0;
            for (int k = 0; k < J->ncomp; k++) J->comp[k].dc_pred = 0;
        }
        if (ns == 1) {
            JpComp *c = &J->comp[scomp[0]];
            int bx = (int)(i % mcus_x), by = (int)(i / mcus_x);
            unsigned char *dst = c->plane + (size_t)by * 8u * (size_t)c->pw + (size_t)bx * 8u;
            if (!jp_decode_block(&b, J, c, dst, c->pw)) return 0;
        } else {
            int mx = (int)(i % mcus_x), my = (int)(i / mcus_x);
            for (int si = 0; si < ns; si++) {
                JpComp *c = &J->comp[scomp[si]];
                for (int v = 0; v < c->v; v++) {
                    for (int h = 0; h < c->h; h++) {
                        size_t off = (size_t)(my * c->v + v) * 8u * (size_t)c->pw
                                   + (size_t)(mx * c->h + h) * 8u;
                        if (!jp_decode_block(&b, J, c, c->plane + off, c->pw)) return 0;
                    }
                }
            }
        }
        if (b.err) return 0;
    }
    size_t mp = b.pos;
    if (jp_sync_marker(d, n, &mp) < 0) { *ppos = n; return 1; }   /* trailing data cut off */
    *ppos = mp;
    return 1;
}

/* ---------------- upsampling + colour conversion ---------------- */
/* Horizontally upsample one component row of cw samples to w samples using the
 * same triangle weights libjpeg's "fancy" upsampling uses (hx == 2). */
static void jp_upsample_row(const unsigned char *src, int cw, int hx, int w, unsigned char *dst) {
    if (cw < 1) { memset(dst, 0, (size_t)w); return; }
    if (hx == 1) {
        for (int x = 0; x < w; x++) dst[x] = src[x < cw ? x : cw - 1];
        return;
    }
    for (int x = 0; x < w; x++) {
        int i = x >> 1;
        int a = src[i < cw ? i : cw - 1];
        if ((x & 1) == 0) {
            int j = i > 0 ? i - 1 : 0;
            dst[x] = (unsigned char)((3 * a + src[j] + 1) >> 2);
        } else {
            int j = i + 1 < cw ? i + 1 : cw - 1;
            dst[x] = (unsigned char)((3 * a + src[j] + 2) >> 2);
        }
    }
}

static int jp_emit_rgb(JpDec *J, unsigned char **out_rgb, int *out_w, int *out_h) {
    int w = J->w, h = J->h, nc = J->ncomp;
    unsigned char *rgb = (unsigned char *)malloc((size_t)w * (size_t)h * 3u);
    unsigned char *r0 = (unsigned char *)malloc((size_t)nc * (size_t)w);
    unsigned char *r1 = (unsigned char *)malloc((size_t)w);
    if (!rgb || !r0 || !r1) { free(rgb); free(r0); free(r1); return 0; }

    for (int y = 0; y < h; y++) {
        for (int ci = 0; ci < nc; ci++) {
            JpComp *c = &J->comp[ci];
            int hx = J->hmax / c->h, vy = J->vmax / c->v;
            if (hx < 1 || hx > 2 || vy < 1 || vy > 2) { free(rgb); free(r0); free(r1); return 0; }
            unsigned char *a = r0 + (size_t)ci * (size_t)w;
            int i = y / vy;
            if (i >= c->ch) i = c->ch - 1;
            jp_upsample_row(c->plane + (size_t)i * (size_t)c->pw, c->cw, hx, w, a);
            if (vy == 2) {
                int j = (y & 1) ? (i + 1 < c->ch ? i + 1 : c->ch - 1) : (i > 0 ? i - 1 : 0);
                jp_upsample_row(c->plane + (size_t)j * (size_t)c->pw, c->cw, hx, w, r1);
                int rnd = (y & 1) ? 2 : 1;
                for (int x = 0; x < w; x++) a[x] = (unsigned char)((3 * a[x] + r1[x] + rnd) >> 2);
            }
        }
        unsigned char *o = rgb + (size_t)y * (size_t)w * 3u;
        if (nc == 1) {
            const unsigned char *Y = r0;
            for (int x = 0; x < w; x++) { o[x * 3] = o[x * 3 + 1] = o[x * 3 + 2] = Y[x]; }
        } else {
            const unsigned char *Y = r0, *Cb = r0 + w, *Cr = r0 + 2 * w;
            for (int x = 0; x < w; x++) {
                int yy = (int)Y[x], cb = (int)Cb[x] - 128, cr = (int)Cr[x] - 128;
                int r = yy + ((91881 * cr + 32768) >> 16);
                int g = yy - ((22554 * cb + 46802 * cr + 32768) >> 16);
                int bl = yy + ((116130 * cb + 32768) >> 16);
                if (r < 0) r = 0; else if (r > 255) r = 255;
                if (g < 0) g = 0; else if (g > 255) g = 255;
                if (bl < 0) bl = 0; else if (bl > 255) bl = 255;
                o[x * 3] = (unsigned char)r;
                o[x * 3 + 1] = (unsigned char)g;
                o[x * 3 + 2] = (unsigned char)bl;
            }
        }
    }
    free(r0); free(r1);
    *out_rgb = rgb; *out_w = w; *out_h = h;
    return 1;
}

/* ---------------- public entry point ---------------- */
static int jpeg_decode_rgb(const unsigned char *d, size_t n,
                           unsigned char **out_rgb, int *out_w, int *out_h) {
    if (out_rgb) *out_rgb = NULL;
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (!d || !out_rgb || !out_w || !out_h) return 0;
    if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return 0;

    JpDec J;
    memset(&J, 0, sizeof(J));
    for (int i = 0; i < JP_MAX_COMP; i++) { J.comp[i].td = J.comp[i].ta = -1; J.comp[i].tq = -1; }

    size_t pos = 2;
    int nscan = 0;
    int ok = 0;

    while (pos + 1 < n) {
        if (d[pos] != 0xFF) break;                      /* end of the marker stream */
        while (pos < n && d[pos] == 0xFF) pos++;        /* skip fill bytes */
        if (pos >= n) break;
        int m = d[pos++];
        if (m == 0xD9) break;                           /* EOI */
        if (m == 0xD8) goto done;                       /* nested SOI */
        if (m == 0x00 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) continue;
        if (pos + 2 > n) goto done;
        int len = ((int)d[pos] << 8) | (int)d[pos + 1];
        if (len < 2 || pos + (size_t)len > n) goto done;
        const unsigned char *pl = d + pos + 2;
        int plen = len - 2;
        if (m == 0xDB) {
            if (!jp_parse_dqt(&J, pl, plen)) goto done;
        } else if (m == 0xC4) {
            if (!jp_parse_dht(&J, pl, plen)) goto done;
        } else if (m == 0xDD) {
            if (plen < 2) goto done;
            J.restart_interval = ((int)pl[0] << 8) | (int)pl[1];
        } else if (m == 0xC0) {
            if (!jp_parse_sof(&J, pl, plen)) goto done;
        } else if (m == 0xDA) {
            if (!J.sof_seen || !J.planes_ok) goto done;
            int scomp[JP_MAX_COMP];
            int ns = 0;
            if (!jp_parse_sos(&J, pl, plen, scomp, &ns)) goto done;
            size_t next = n;
            if (!jp_decode_scan(&J, d, n, pos + (size_t)len, scomp, ns, &next)) goto done;
            nscan++;
            pos = next;
            continue;
        } else if ((m >= 0xC1 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC)) {
            goto done;                                  /* unsupported SOF / coding process */
        }
        /* APPn, COM, DNL, DHP, EXP, DAC, JPGn, ... : skipped */
        pos += (size_t)len;
    }

    if (!J.sof_seen || nscan < 1 || !J.planes_ok) goto done;
    ok = jp_emit_rgb(&J, out_rgb, out_w, out_h);

done:
    jp_free_planes(&J);
    if (!ok) { if (out_rgb) *out_rgb = NULL; if (out_w) *out_w = 0; if (out_h) *out_h = 0; }
    return ok;
}
#endif /* AURORA_JPEG_H */
