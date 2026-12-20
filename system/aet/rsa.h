#ifndef AETHER_RSA_H
#define AETHER_RSA_H
#include <stddef.h>
/* Verify an RSA-2048 PKCS#1 v1.5 SHA-256 signature. n_hex = modulus (512 hex chars),
 * e_hex = public exponent hex (e.g. "010001"), sig = 256-byte signature,
 * digest = 32-byte SHA-256 digest of the signed data. Returns 1 on match. */
int rsa_verify_sha256(const char *n_hex, const char *e_hex,
                      const unsigned char *sig, size_t sig_len,
                      const unsigned char digest[32]);
#endif
