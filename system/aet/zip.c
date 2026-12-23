/* Minimal ZIP reader/writer with zlib raw deflate */
#include "zip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

static unsigned rd16(const unsigned char *p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned rd32(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}
static void wr16(unsigned char *p, unsigned v) { p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; }
static void wr32(unsigned char *p, unsigned v) {
    p[0] = v & 0xff; p[1] = (v >> 8) & 0xff; p[2] = (v >> 16) & 0xff; p[3] = (v >> 24) & 0xff;
}

static int inflate_raw(const unsigned char *src, size_t slen, unsigned char *dst, size_t dlen, size_t *out_len) {
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return -1;
    z.next_in = (Bytef *)src;
    z.avail_in = (uInt)slen;
    z.next_out = dst;
    z.avail_out = (uInt)dlen;
    int r = inflate(&z, Z_FINISH);
    if (r != Z_STREAM_END && r != Z_OK) { inflateEnd(&z); return -1; }
    if (out_len) *out_len = z.total_out;
    inflateEnd(&z);
    return 0;
}

int zip_read_file(const char *path, zip_iter_fn fn, void *user) {
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "zip: cannot open %s\n", path); return -1; }
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < 22) { fclose(f); fprintf(stderr, "zip: file too small\n"); return -1; }
    unsigned char *buf = (unsigned char *)malloc((size_t)fsz);
    if (!buf || fread(buf, 1, (size_t)fsz, f) != (size_t)fsz) { free(buf); fclose(f); return -1; }
    fclose(f);
    long eocd = -1;
    long min = fsz - 65557;
    if (min < 0) min = 0;
    for (long i = fsz - 22; i >= min; i--) {
        if (rd32(buf + i) == 0x06054b50) { eocd = i; break; }
    }
    if (eocd < 0) { fprintf(stderr, "zip: no end-of-central-directory\n"); free(buf); return -1; }
    unsigned nent = rd16(buf + eocd + 10);
    unsigned cd_off = rd32(buf + eocd + 16);
    long p = cd_off;
    int rc = 0;
    for (unsigned i = 0; i < nent; i++) {
        if (p + 46 > fsz || rd32(buf + p) != 0x02014b50) { fprintf(stderr, "zip: bad central directory\n"); rc = -1; break; }
        unsigned method = rd16(buf + p + 10);
        unsigned csize = rd32(buf + p + 20);
        unsigned usize = rd32(buf + p + 24);
        unsigned nlen = rd16(buf + p + 28);
        unsigned elen = rd16(buf + p + 30);
        unsigned clen = rd16(buf + p + 32);
        unsigned loff = rd32(buf + p + 42);
        char name[512];
        if ((long)p + 46 + (long)nlen + (long)elen + (long)clen > fsz) { fprintf(stderr, "zip: truncated central directory\n"); rc = -1; break; }
        if (nlen >= sizeof(name)) { fprintf(stderr, "zip: name too long\n"); rc = -1; break; }
        memcpy(name, buf + p + 46, nlen); name[nlen] = 0;
        if ((long)loff + 30 > fsz || rd32(buf + loff) != 0x04034b50) { fprintf(stderr, "zip: bad local header\n"); rc = -1; break; }
        unsigned lnlen = rd16(buf + loff + 26);
        unsigned lelen = rd16(buf + loff + 28);
        long doff = (long)loff + 30 + lnlen + lelen;
        if (doff + (long)csize > fsz) { fprintf(stderr, "zip: data out of range\n"); rc = -1; break; }
        unsigned char *out = NULL;
        size_t olen = 0;
        if (method == 0) {
            /* stored entries must have usize == csize and stay inside the file */
            if (usize != csize || doff + (long)usize > fsz) { fprintf(stderr, "zip: bad stored entry %s\n", name); rc = -1; break; }
            out = (unsigned char *)malloc(usize ? usize : 1);
            if (!out) { fprintf(stderr, "zip: out of memory\n"); rc = -1; break; }
            if (usize) memcpy(out, buf + doff, usize);
            olen = usize;
        } else if (method == 8) {
            if (usize > 256u * 1024u * 1024u) { fprintf(stderr, "zip: entry too large: %s\n", name); rc = -1; break; }
            out = (unsigned char *)malloc(usize ? usize : 1);
            if (!out) { fprintf(stderr, "zip: out of memory\n"); rc = -1; break; }
            size_t got = 0;
            if (inflate_raw(buf + doff, csize, out, usize, &got) < 0) {
                fprintf(stderr, "zip: inflate failed for %s\n", name);
                free(out); rc = -1; break;
            }
            olen = got;
        } else {
            fprintf(stderr, "zip: unsupported compression method %u for %s\n", method, name);
            rc = -1; break;
        }
        int cb = fn(name, out, olen, user);
        free(out);
        if (cb) { rc = cb; break; }
        p += 46 + nlen + elen + clen;
    }
    free(buf);
    return rc;
}

typedef struct {
    unsigned char *data;
    size_t len, cap;
} Buf;
static void put(Buf *b, const void *p, size_t n) {
    if (b->len + n > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 4096;
        while (b->len + n > b->cap) b->cap *= 2;
        b->data = (unsigned char *)realloc(b->data, b->cap);
    }
    memcpy(b->data + b->len, p, n);
    b->len += n;
}
static void put16(Buf *b, unsigned v) { unsigned char t[2]; wr16(t, v); put(b, t, 2); }
static void put32(Buf *b, unsigned v) { unsigned char t[4]; wr32(t, v); put(b, t, 4); }

static int deflate_raw(const unsigned char *src, size_t slen, unsigned char **out, size_t *outlen) {
    z_stream z;
    memset(&z, 0, sizeof(z));
    if (deflateInit2(&z, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK) return -1;
    size_t cap = deflateBound(&z, (uLong)slen);
    unsigned char *dst = (unsigned char *)malloc(cap ? cap : 16);
    z.next_in = (Bytef *)src;
    z.avail_in = (uInt)slen;
    z.next_out = dst;
    z.avail_out = (uInt)cap;
    int r = deflate(&z, Z_FINISH);
    if (r != Z_STREAM_END) { deflateEnd(&z); free(dst); return -1; }
    *outlen = z.total_out;
    *out = dst;
    deflateEnd(&z);
    return 0;
}

int zip_write_file(const char *path, const char **names, const unsigned char *const *datas,
                   const size_t *sizes, int count) {
    Buf out = {0};
    Buf cd = {0};
    for (int i = 0; i < count; i++) {
        unsigned offset = (unsigned)out.len;
        unsigned crc = (unsigned)crc32(0, datas[i], (uInt)sizes[i]);
        unsigned char *comp = NULL;
        size_t clen = 0;
        if (deflate_raw(datas[i], sizes[i], &comp, &clen) < 0) return -1;
        unsigned method = 8;
        unsigned nlen = (unsigned)strlen(names[i]);
        put32(&out, 0x04034b50);
        put16(&out, 20); put16(&out, 0); put16(&out, method);
        put16(&out, 0); put16(&out, 0x21); /* time/date fixed */
        put32(&out, crc); put32(&out, (unsigned)clen); put32(&out, (unsigned)sizes[i]);
        put16(&out, nlen); put16(&out, 0);
        put(&out, names[i], nlen);
        put(&out, comp, clen);
        free(comp);
        put32(&cd, 0x02014b50);
        put16(&cd, 20); put16(&cd, 20); put16(&cd, 0); put16(&cd, method);
        put16(&cd, 0); put16(&cd, 0x21);
        put32(&cd, crc); put32(&cd, (unsigned)clen); put32(&cd, (unsigned)sizes[i]);
        put16(&cd, nlen); put16(&cd, 0); put16(&cd, 0);
        put16(&cd, 0); put16(&cd, 0); put32(&cd, 0);
        put32(&cd, offset);
        put(&cd, names[i], nlen);
    }
    unsigned cd_off = (unsigned)out.len;
    put(&out, cd.data, cd.len);
    put32(&out, 0x06054b50);
    put16(&out, 0); put16(&out, 0);
    put16(&out, (unsigned)count); put16(&out, (unsigned)count);
    put32(&out, (unsigned)cd.len); put32(&out, cd_off);
    put16(&out, 0);
    free(cd.data);
    FILE *f = fopen(path, "wb");
    if (!f) { free(out.data); fprintf(stderr, "zip: cannot write %s\n", path); return -1; }
    size_t w = fwrite(out.data, 1, out.len, f);
    fclose(f);
    int ok = (w == out.len) ? 0 : -1;
    free(out.data);
    return ok;
}
