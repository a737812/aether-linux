p='/sandbox/workspace/aether/system/aet/aet.c'
s=open(p).read()

a='static int cmd_update(void) {'
assert a in s
sigfn = r'''/* ---- repository signature (HMAC-SHA256, key in /etc/aether/repo.key) ---- */
static const char *repo_key(size_t *klen) {
    static char key[128];
    const char *e = getenv("AETHER_REPO_KEY");
    if (e && *e) { *klen = strlen(e); return e; }
    char path[600];
    snprintf(path, sizeof(path), "%s", rp("/etc/aether/repo.key"));
    FILE *f = fopen(path, "r");
    if (f) {
        size_t n = fread(key, 1, sizeof(key) - 1, f);
        fclose(f);
        while (n > 0 && (key[n - 1] == '\n' || key[n - 1] == '\r' || key[n - 1] == ' ')) n--;
        key[n] = 0;
        if (n > 0) { *klen = n; return key; }
    }
    strcpy(key, "aether-repo-key-v1");
    *klen = strlen(key);
    return key;
}
static void hmac_sha256_hex(const unsigned char *key, size_t klen, const unsigned char *msg, size_t mlen, char out[65]) {
    unsigned char k0[64];
    memset(k0, 0, 64);
    if (klen > 64) {
        char hx[65];
        sha256_hex(key, klen, hx);
        for (int i = 0; i < 32; i++) {
            char b[3] = { hx[i * 2], hx[i * 2 + 1], 0 };
            k0[i] = (unsigned char)strtoul(b, NULL, 16);
        }
    } else memcpy(k0, key, klen);
    size_t tot = 64 + (mlen > 32 ? mlen : 32);
    unsigned char *buf = (unsigned char *)malloc(tot);
    if (!buf) { out[0] = 0; return; }
    for (int i = 0; i < 64; i++) buf[i] = (unsigned char)(k0[i] ^ 0x36);
    memcpy(buf + 64, msg, mlen);
    char inner[65];
    sha256_hex(buf, 64 + mlen, inner);
    for (int i = 0; i < 64; i++) buf[i] = (unsigned char)(k0[i] ^ 0x5c);
    for (int i = 0; i < 32; i++) {
        char b[3] = { inner[i * 2], inner[i * 2 + 1], 0 };
        buf[64 + i] = (unsigned char)strtoul(b, NULL, 16);
    }
    sha256_hex(buf, 96, out);
    free(buf);
}
static int verify_repo_index(const char *index_path, const char *sig_path) {
    size_t sz = 0;
    unsigned char *data = read_file(index_path, &sz);
    if (!data) return -1;
    size_t sl = 0;
    unsigned char *sigraw = read_file(sig_path, &sl);
    if (!sigraw) { free(data); return 0; /* unsigned */ }
    char expect[65];
    expect[0] = 0;
    size_t nl = 0;
    while (nl < sl && nl < 64 && (sigraw[nl] == ' ' || sigraw[nl] == '\t')) nl++;
    size_t k = 0;
    while (nl + k < sl && k < 64) {
        char c = (char)sigraw[nl + k];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) break;
        expect[k] = c;
        k++;
    }
    expect[k] = 0;
    free(sigraw);
    size_t kl = 0;
    const char *key = repo_key(&kl);
    char got[65];
    hmac_sha256_hex((const unsigned char *)key, kl, data, sz, got);
    free(data);
    if (strlen(expect) != 64) return -1;
    for (int i = 0; i < 64; i++) {
        char a = expect[i], b = got[i];
        if (a >= 'A' && a <= 'F') a = (char)(a - 'A' + 'a');
        if (a != b) return -1;
    }
    return 1;
}
static int cmd_sign(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: aet sign <file>\n"); return 2; }
    size_t sz = 0;
    unsigned char *data = read_file(argv[2], &sz);
    if (!data) { fprintf(stderr, "aet: cannot read %s\n", argv[2]); return 1; }
    size_t kl = 0;
    const char *key = repo_key(&kl);
    char hex[65];
    hmac_sha256_hex((const unsigned char *)key, kl, data, sz, hex);
    free(data);
    char outp[600];
    snprintf(outp, sizeof(outp), "%s.sig", argv[2]);
    if (write_file(outp, hex, strlen(hex), 0644) != 0) { fprintf(stderr, "aet: cannot write %s\n", outp); return 1; }
    printf("signed %s -> %s (hmac-sha256 %s)\n", argv[2], outp, hex);
    return 0;
}

'''
s=s.replace(a, sigfn+a, 1)

old='''        if (http_get(url, tmp) == 0 && access(tmp, R_OK) == 0) {
            rename(tmp, cache);
            printf("aet: updated %s\\n", urls[i]);
            ok++;
        } else {'''
new='''        if (http_get(url, tmp) == 0 && access(tmp, R_OK) == 0) {
            char sigurl[420], sigtmp[720];
            snprintf(sigurl, sizeof(sigurl), "%s/index.sig", urls[i]);
            snprintf(sigtmp, sizeof(sigtmp), "%s.sig.tmp", cache);
            unlink(sigtmp);
            int have_sig = (http_get(sigurl, sigtmp) == 0 && access(sigtmp, R_OK) == 0);
            int vr = verify_repo_index(tmp, sigtmp);
            unlink(sigtmp);
            if (have_sig && vr != 1) {
                fprintf(stderr, "aet: SIGNATURE MISMATCH for %s — refusing unsigned/tampered index\\n", urls[i]);
                unlink(tmp);
                continue;
            }
            if (!have_sig) fprintf(stderr, "aet: note: %s has no index.sig (unsigned repository)\\n", urls[i]);
            rename(tmp, cache);
            printf("aet: updated %s%s\\n", urls[i], have_sig ? " (signature ok)" : "");
            ok++;
        } else {'''
assert old in s; s=s.replace(old,new,1)

old='''    if (strcmp(cmd, "run") == 0) return cmd_run(argc, argv);'''
new='''    if (strcmp(cmd, "run") == 0) return cmd_run(argc, argv);
    if (strcmp(cmd, "sign") == 0) return cmd_sign(argc, argv);'''
assert old in s; s=s.replace(old,new,1)
open(p,'w').write(s)
print('aet ok')
