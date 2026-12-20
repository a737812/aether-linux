/* rsa.c — RSA-2048 PKCS#1 v1.5 / SHA-256 signature verification (Montgomery).
 * No bignum library: fixed 2048-bit, 32-bit limbs, public exponent as hex. */
#include "rsa.h"
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define RLIMBS 64

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static void hex2limbs(const char *hex, uint32_t *out, int nlimbs) {
    for (int i = 0; i < nlimbs; i++) out[i] = 0;
    size_t l = strlen(hex);
    if (l > (size_t)nlimbs * 8) l = (size_t)nlimbs * 8;
    const char *end = hex + l;
    for (int i = 0; i < nlimbs && end > hex; i++) {
        uint32_t v = 0;
        for (int k = 0; k < 8 && end > hex; k++) {
            end--;
            int h = hexval(*end);
            if (h < 0) h = 0;
            v |= ((uint32_t)h) << (4 * k);
        }
        out[i] = v;
    }
}
static void limbs2hex_rev(const uint32_t *a, int nlimbs, char *out) {
    /* big-endian hex (512 chars + NUL) */
    char *p = out;
    for (int i = nlimbs - 1; i >= 0; i--) {
        p += sprintf(p, "%08x", a[i]);
    }
}
static int limbs_ge(const uint32_t *a, const uint32_t *b) {
    for (int i = RLIMBS - 1; i >= 0; i--) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return 1;
}
static void limbs_sub(uint32_t *a, const uint32_t *b) {
    uint64_t borrow = 0;
    for (int i = 0; i < RLIMBS; i++) {
        uint64_t v = (uint64_t)a[i] - (uint64_t)b[i] - borrow;
        a[i] = (uint32_t)v;
        borrow = (v >> 63) & 1;
    }
}
static void limbs_dbl_mod(uint32_t *a, const uint32_t *n) {
    uint32_t carry = 0;
    for (int i = 0; i < RLIMBS; i++) {
        uint32_t nc = a[i] >> 31;
        a[i] = (a[i] << 1) | carry;
        carry = nc;
    }
    if (carry || limbs_ge(a, n)) limbs_sub(a, n);
}
static void mont_mul(const uint32_t *a, const uint32_t *b, uint32_t *r, const uint32_t *n, uint32_t n0inv) {
    uint32_t t[RLIMBS + 2];
    memset(t, 0, sizeof(t));
    for (int i = 0; i < RLIMBS; i++) {
        uint64_t carry = 0;
        uint64_t bi = b[i];
        for (int j = 0; j < RLIMBS; j++) {
            uint64_t v = (uint64_t)t[j] + (uint64_t)a[j] * bi + carry;
            t[j] = (uint32_t)v;
            carry = v >> 32;
        }
        uint64_t v = (uint64_t)t[RLIMBS] + carry;
        t[RLIMBS] = (uint32_t)v;
        t[RLIMBS + 1] = (uint32_t)(v >> 32);
        uint32_t m = t[0] * n0inv;
        carry = 0;
        for (int j = 0; j < RLIMBS; j++) {
            uint64_t w = (uint64_t)t[j] + (uint64_t)m * n[j] + carry;
            t[j] = (uint32_t)w;
            carry = w >> 32;
        }
        v = (uint64_t)t[RLIMBS] + carry;
        t[RLIMBS] = (uint32_t)v;
        t[RLIMBS + 1] += (uint32_t)(v >> 32);
        for (int j = 0; j <= RLIMBS; j++) t[j] = t[j + 1];
        t[RLIMBS + 1] = 0;
    }
    /* final conditional subtract: value < 2n, extra word t[RLIMBS] possible */
    if (t[RLIMBS] || limbs_ge(t, n)) limbs_sub(t, n);
    memcpy(r, t, sizeof(uint32_t) * RLIMBS);
}
int rsa_verify_sha256(const char *n_hex, const char *e_hex,
                      const unsigned char *sig, size_t sig_len,
                      const unsigned char digest[32]) {
    if (sig_len != 256 || strlen(n_hex) != 512) return 0;
    uint32_t n[RLIMBS], s[RLIMBS], x[RLIMBS], y[RLIMBS], r2[RLIMBS], one[RLIMBS], tmp[RLIMBS];
    hex2limbs(n_hex, n, RLIMBS);
    if ((n[0] & 1u) == 0) return 0;
    /* signature bytes (big-endian) -> limbs; reject if sig >= n */
    char shex[513];
    for (int i = 0; i < 256; i++) sprintf(shex + i * 2, "%02x", sig[i]);
    hex2limbs(shex, s, RLIMBS);
    if (limbs_ge(s, n) && memcmp(s, n, sizeof(n)) != 0) return 0;
    /* n0inv = -n^{-1} mod 2^32 (Newton) */
    uint32_t inv = 1;
    for (int i = 0; i < 5; i++) inv *= 2u - n[0] * inv;
    uint32_t n0inv = (uint32_t)(0u - inv);
    /* R^2 mod n via 4096 doublings of 1 */
    memset(r2, 0, sizeof(r2));
    r2[0] = 1;
    for (int i = 0; i < 2 * 32 * RLIMBS; i++) { limbs_dbl_mod(r2, n); (void)tmp; }
    memset(one, 0, sizeof(one));
    one[0] = 1;
    memcpy(x, s, sizeof(x));
    mont_mul(x, r2, x, n, n0inv);            /* x in Montgomery domain */
    mont_mul(one, r2, y, n, n0inv);          /* y = 1 in Montgomery domain */
    size_t el = strlen(e_hex);
    for (size_t ei = 0; ei < el; ei++) {
        int h = hexval(e_hex[ei]);
        if (h < 0) return 0;
        for (int bit = 3; bit >= 0; bit--) {
            mont_mul(y, y, y, n, n0inv);
            if (h & (1 << bit)) mont_mul(y, x, y, n, n0inv);
        }
    }
    mont_mul(y, one, y, n, n0inv);           /* back to normal domain */
    char outhex[513];
    limbs2hex_rev(y, RLIMBS, outhex);
    /* expected PKCS#1 v1.5: 00 01 FF..FF 00 || DigestInfo(SHA-256) || digest */
    static const char prefix[] = "3031300d060960864801650304020105000420";
    char expect[513];
    int pos = 0;
    expect[pos++] = '0'; expect[pos++] = '0';
    expect[pos++] = '0'; expect[pos++] = '1';
    while (pos < 512 - 2 - (int)strlen(prefix) - 64) { expect[pos++] = 'f'; expect[pos++] = 'f'; }
    expect[pos++] = '0'; expect[pos++] = '0';
    strcpy(expect + pos, prefix);
    pos += (int)strlen(prefix);
    for (int i = 0; i < 32; i++) { sprintf(expect + pos + i * 2, "%02x", digest[i]); }
    pos += 64;
    expect[pos] = 0;
    return strcmp(outhex, expect) == 0;
}
