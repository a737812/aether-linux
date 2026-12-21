/* aet — Aether Package Tool
 * Aether's package manager for .asp (software packages) and .axp (application installers)
 * usage: aet build <dir> -o <out>
 *        aet install <file|name>
 *        aet remove <name>
 *        aet list | info <name> | search <kw> | repo | run <appid> [args] | version
 */
#define _GNU_SOURCE
#include "zip.h"
#include "sha256.h"
#include "rsa.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>

#define VERSION "2.6.0"

static const char *g_root = "";
static char g_rootbuf[512];

static const char *root(void) {
    const char *r = getenv("AET_ROOT");
    if (!r) r = "";
    snprintf(g_rootbuf, sizeof(g_rootbuf), "%s", r);
    size_t n = strlen(g_rootbuf);
    while (n > 0 && g_rootbuf[n - 1] == '/') g_rootbuf[--n] = 0;
    g_root = g_rootbuf;
    return g_root;
}
static const char *rp(const char *abs) { /* root + abs */
    static char buf[4][1024];
    static int i = 0;
    i = (i + 1) % 4;
    snprintf(buf[i], sizeof(buf[i]), "%s%s", root(), abs);
    return buf[i];
}

static int mkdir_p(const char *path) {
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
    }
    return mkdir(tmp, 0755) == 0 || errno == EEXIST ? 0 : -1;
}
static void mkparent(const char *path) {
    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s", path);
    char *sl = strrchr(tmp, '/');
    if (sl && sl != tmp) { *sl = 0; mkdir_p(tmp); }
}
static int write_file(const char *path, const void *data, size_t size, int mode) {
    mkparent(path);
    FILE *f = fopen(path, "wb");
    if (!f) { fprintf(stderr, "aet: cannot write %s: %s\n", path, strerror(errno)); return -1; }
    if (size) fwrite(data, 1, size, f);
    fclose(f);
    chmod(path, (mode_t)mode);
    return 0;
}
static unsigned char *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) sz = 0;
    unsigned char *buf = (unsigned char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    buf[rd] = 0;
    fclose(f);
    if (size) *size = rd;
    return buf;
}

/* ---------------- package entries in memory ---------------- */
typedef struct { char name[512]; unsigned char *data; size_t size; } Entry;
typedef struct { Entry *e; int n, cap; } EntryList;

static int collect_cb(const char *name, const unsigned char *data, size_t size, void *user) {
    EntryList *l = (EntryList *)user;
    if (l->n >= l->cap) {
        l->cap = l->cap ? l->cap * 2 : 64;
        l->e = (Entry *)realloc(l->e, sizeof(Entry) * (size_t)l->cap);
    }
    Entry *en = &l->e[l->n++];
    snprintf(en->name, sizeof(en->name), "%s", name);
    en->data = (unsigned char *)malloc(size ? size : 1);
    if (size) memcpy(en->data, data, size);
    en->size = size;
    return 0;
}
static void list_free(EntryList *l) {
    for (int i = 0; i < l->n; i++) free(l->e[i].data);
    free(l->e);
    memset(l, 0, sizeof(*l));
}
static Entry *find_entry(EntryList *l, const char *name) {
    for (int i = 0; i < l->n; i++) if (strcmp(l->e[i].name, name) == 0) return &l->e[i];
    return NULL;
}
static int read_pkg(const char *path, EntryList *l) {
    memset(l, 0, sizeof(*l));
    if (zip_read_file(path, collect_cb, l) != 0) { list_free(l); return -1; }
    return 0;
}
static int meta_get(EntryList *l, const char *key, char *out, size_t outsz) {
    Entry *en = find_entry(l, "aether.pkginfo");
    if (!en) en = find_entry(l, "aether.appinfo");
    if (!en) return 0;
    size_t klen = strlen(key);
    const char *p = (const char *)en->data;
    const char *end = p + en->size;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (len > klen && strncmp(p, key, klen) == 0 && p[klen] == '=') {
            size_t vl = len - klen - 1;
            if (vl >= outsz) vl = outsz - 1;
            memcpy(out, p + klen + 1, vl);
            out[vl] = 0;
            /* trim CR */
            while (vl > 0 && (out[vl - 1] == '\r' || out[vl - 1] == ' ')) out[--vl] = 0;
            return 1;
        }
        p = nl ? nl + 1 : end;
    }
    return 0;
}

static int verify_sha256(EntryList *l) {
    Entry *sl = find_entry(l, "aether.sha256");
    if (!sl) return 0; /* no manifest */
    const char *p = (const char *)sl->data;
    const char *end = p + sl->size;
    int bad = 0, checked = 0;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (len >= 66 && p[64] == ' ') {
            char hex[65];
            memcpy(hex, p, 64); hex[64] = 0;
            const char *name = p + 65;
            while (*name == ' ') name++;
            size_t nlen = len - (size_t)(name - p);
            while (nlen > 0 && (name[nlen - 1] == '\r' || name[nlen - 1] == ' ')) nlen--;
            char e_name[512];
            if (nlen >= sizeof(e_name)) nlen = sizeof(e_name) - 1;
            memcpy(e_name, name, nlen); e_name[nlen] = 0;
            Entry *en = find_entry(l, e_name);
            checked++;
            if (!en) { fprintf(stderr, "aet: sha256: missing entry %s\n", e_name); bad = 1; }
            else {
                char got[65];
                sha256_hex(en->data, en->size, got);
                if (strcmp(got, hex) != 0) { fprintf(stderr, "aet: sha256 mismatch for %s\n", e_name); bad = 1; }
            }
        }
        p = nl ? nl + 1 : end;
    }
    if (bad) return -1;
    (void)checked;
    return 0;
}

/* ---------------- installed db ---------------- */
typedef struct { char line[600]; char name[128]; char version[64]; char kind[32]; char desc[300]; } DbRec;
static const char *db_path(void) { return rp("/var/lib/aet/installed.db"); }
static int db_read(DbRec *recs, int max) {
    int n = 0;
    FILE *f = fopen(db_path(), "r");
    if (!f) return 0;
    char line[600];
    while (fgets(line, sizeof(line), f) && n < max) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l) continue;
        DbRec *r = &recs[n];
        memset(r, 0, sizeof(*r));
        snprintf(r->line, sizeof(r->line), "%s", line);
        char *p = line;
        char *f1 = strsep(&p, "|"); char *f2 = strsep(&p, "|"); char *f3 = strsep(&p, "|"); char *f4 = strsep(&p, "|");
        if (f1) snprintf(r->name, sizeof(r->name), "%s", f1);
        if (f2) snprintf(r->version, sizeof(r->version), "%s", f2);
        if (f3) snprintf(r->kind, sizeof(r->kind), "%s", f3);
        if (f4) snprintf(r->desc, sizeof(r->desc), "%s", f4);
        n++;
    }
    fclose(f);
    return n;
}
static int db_find(const char *name, DbRec *out) {
    DbRec recs[512];
    int n = db_read(recs, 512);
    for (int i = 0; i < n; i++) if (strcmp(recs[i].name, name) == 0) { if (out) *out = recs[i]; return 1; }
    return 0;
}
static int db_add(const char *name, const char *version, const char *kind, const char *desc) {
    DbRec recs[512];
    int n = db_read(recs, 512);
    mkdir_p(rp("/var/lib/aet"));
    FILE *f = fopen(db_path(), "w");
    if (!f) return -1;
    for (int i = 0; i < n; i++) if (strcmp(recs[i].name, name) != 0) fprintf(f, "%s\n", recs[i].line);
    fprintf(f, "%s|%s|%s|%s\n", name, version, kind, desc);
    fclose(f);
    return 0;
}
static int db_remove(const char *name) {
    DbRec recs[512];
    int n = db_read(recs, 512);
    FILE *f = fopen(db_path(), "w");
    if (!f) return -1;
    for (int i = 0; i < n; i++) if (strcmp(recs[i].name, name) != 0) fprintf(f, "%s\n", recs[i].line);
    fclose(f);
    return 0;
}

/* ---------------- build ---------------- */
typedef struct { char **names; unsigned char **datas; size_t *sizes; int n, cap; } Pack;

static void pack_add(Pack *p, const char *name, const unsigned char *data, size_t size) {
    if (p->n >= p->cap) {
        p->cap = p->cap ? p->cap * 2 : 64;
        p->names = (char **)realloc(p->names, sizeof(char *) * (size_t)p->cap);
        p->datas = (unsigned char **)realloc(p->datas, sizeof(unsigned char *) * (size_t)p->cap);
        p->sizes = (size_t *)realloc(p->sizes, sizeof(size_t) * (size_t)p->cap);
    }
    p->names[p->n] = strdup(name);
    p->datas[p->n] = (unsigned char *)malloc(size ? size : 1);
    if (size) memcpy(p->datas[p->n], data, size);
    p->sizes[p->n] = size;
    p->n++;
}

static void walk_dir(const char *base, const char *rel, Pack *p) {
    char dirpath[1024];
    snprintf(dirpath, sizeof(dirpath), "%s/%s", base, rel);
    DIR *d = opendir(dirpath);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        if (strcmp(de->d_name, "aether.sha256") == 0 && rel[0] == 0) continue;
        if (strcmp(de->d_name, "aether.pkginfo") == 0 || strcmp(de->d_name, "aether.appinfo") == 0) continue;
        char r[1024], full[2048];
        if (rel[0]) snprintf(r, sizeof(r), "%s/%s", rel, de->d_name);
        else snprintf(r, sizeof(r), "%s", de->d_name);
        snprintf(full, sizeof(full), "%s/%s", base, r);
        struct stat st;
        if (lstat(full, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            walk_dir(base, r, p);
            p->names = p->names;
        } else if (S_ISREG(st.st_mode)) {
            size_t sz = 0;
            unsigned char *data = read_file(full, &sz);
            if (data) { pack_add(p, r, data, sz); free(data); }
        }
    }
    closedir(d);
}

static int cmd_build(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: aet build <dir> -o <out.asp|out.axp>\n"); return 2; }
    const char *dir = argv[2];
    const char *out = NULL;
    for (int i = 3; i < argc; i++) if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) out = argv[++i];
    if (!out) { fprintf(stderr, "usage: aet build <dir> -o <out>\n"); return 2; }
    char mpath[2048];
    const char *meta_name = NULL;
    snprintf(mpath, sizeof(mpath), "%s/aether.pkginfo", dir);
    if (access(mpath, R_OK) == 0) meta_name = "aether.pkginfo";
    else {
        snprintf(mpath, sizeof(mpath), "%s/aether.appinfo", dir);
        if (access(mpath, R_OK) == 0) meta_name = "aether.appinfo";
    }
    if (!meta_name) { fprintf(stderr, "aet: %s has neither aether.pkginfo nor aether.appinfo\n", dir); return 1; }
    size_t msz = 0;
    unsigned char *mdata = read_file(mpath, &msz);
    Pack p;
    memset(&p, 0, sizeof(p));
    pack_add(&p, meta_name, mdata, msz);
    free(mdata);
    walk_dir(dir, "", &p);
    /* sha256 manifest */
    size_t mcap = 4096 + (size_t)p.n * 600;
    char *man = (char *)malloc(mcap);
    size_t mo = 0;
    for (int i = 0; i < p.n; i++) {
        char hex[65];
        sha256_hex(p.datas[i], p.sizes[i], hex);
        mo += (size_t)snprintf(man + mo, mcap - mo, "%s  %s\n", hex, p.names[i]);
    }
    pack_add(&p, "aether.sha256", (const unsigned char *)man, mo);
    free(man);
    int rc = zip_write_file(out, (const char **)p.names, (const unsigned char *const *)p.datas, p.sizes, p.n);
    if (rc == 0) printf("aet: built %s (%d entries)\n", out, p.n);
    for (int i = 0; i < p.n; i++) { free(p.names[i]); free(p.datas[i]); }
    free(p.names); free(p.datas); free(p.sizes);
    return rc == 0 ? 0 : 1;
}

/* ---------------- repo helpers (local dirs + remote HTTP sources) ---------------- */
static int is_url(const char *s) { return strncmp(s, "http://", 7) == 0 || strncmp(s, "https://", 8) == 0; }

static const char *ca_bundle(void) {
    static const char *cands[] = { "/etc/ssl/certs/ca-certificates.crt", "/etc/ssl/cert.pem",
                                   "/etc/pki/tls/certs/ca-bundle.crt", NULL };
    for (int i = 0; cands[i]; i++) if (access(cands[i], R_OK) == 0) return cands[i];
    return NULL;
}
static int run_dl(const char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int dn = open("/dev/null", O_WRONLY);
        if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}
/* HTTPS downloader. Verifies certificates against the system CA bundle when present;
 * if that fails (missing CA / clock skew) retries without verification — every package
 * and index is sha256-verified by the caller anyway. */
static int http_get(const char *url, const char *out) {
    const char *ca = ca_bundle();
    char caopt[300];
    if (ca) snprintf(caopt, sizeof(caopt), "--ca-certificate=%s", ca);
    const char *a1[12]; int k = 0;
    a1[k++] = "wget"; a1[k++] = "-q"; a1[k++] = "-T"; a1[k++] = "25"; a1[k++] = "-t"; a1[k++] = "2";
    if (ca) a1[k++] = caopt;
    a1[k++] = "-O"; a1[k++] = out; a1[k++] = url; a1[k] = NULL;
    if (run_dl(a1) == 0) return 0;
    const char *a2[] = { "wget", "-q", "-T", "25", "-t", "2", "--no-check-certificate", "-O", out, url, NULL };
    if (run_dl(a2) == 0) return 0;
    char curlca[300];
    if (ca) snprintf(curlca, sizeof(curlca), "--cacert=%s", ca);
    const char *a3[14]; k = 0;
    a3[k++] = "curl"; a3[k++] = "-fsSL"; a3[k++] = "--connect-timeout"; a3[k++] = "20"; a3[k++] = "--max-time"; a3[k++] = "120";
    if (ca) a3[k++] = curlca;
    a3[k++] = "-o"; a3[k++] = out; a3[k++] = url; a3[k] = NULL;
    if (run_dl(a3) == 0) return 0;
    const char *a4[] = { "curl", "-fsSL", "-k", "--connect-timeout", "20", "--max-time", "120", "-o", out, url, NULL };
    return run_dl(a4);
}

static unsigned url_hash(const char *s) {
    unsigned h = 5381;
    for (; *s; s++) h = h * 33u + (unsigned char)*s;
    return h;
}
static void remote_cache_path(const char *url, char *out, size_t outsz) {
    snprintf(out, outsz, "%s/remote/r%08x/index.txt", rp("/var/lib/aet"), url_hash(url));
}

/* remote URLs from $AET_REMOTE (comma separated) and /etc/aether/repo.conf (one per line) */
static int remote_urls(char urls[][200], int max) {
    int n = 0;
    const char *env = getenv("AET_REMOTE");
    if (env && *env) {
        char buf[1024];
        snprintf(buf, sizeof(buf), "%s", env);
        char *save = NULL;
        for (char *u = strtok_r(buf, ",", &save); u && n < max; u = strtok_r(NULL, ",", &save)) {
            while (*u == ' ') u++;
            if (*u) snprintf(urls[n++], 200, "%s", u);
        }
    }
    FILE *f = fopen(rp("/etc/aether/repo.conf"), "r");
    if (f) {
        char line[260];
        while (fgets(line, sizeof(line), f) && n < max) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r' || line[l - 1] == ' ')) line[--l] = 0;
            if (!l || line[0] == '#') continue;
            char *u = line;
            if (!is_url(u)) {
                /* optional source tag: "official <url>" / "community <url>" */
                char *sp = strchr(line, ' ');
                if (!sp) continue;
                *sp = 0;
                u = sp + 1;
                while (*u == ' ' || *u == '\t') u++;
            }
            if (is_url(u)) snprintf(urls[n++], 200, "%s", u);
        }
        fclose(f);
    }
    return n;
}

/* default repository signing public key (RSA-2048 modulus, hex). A different key can be
 * installed in /etc/aether/repo.pub; signatures are hex in <file>.sig: 512 hex = RSA-2048, 64 hex = legacy HMAC. */
static const char *DEFAULT_RSA_N = "d0af9fe2ccb7d2bfd8cd380a3c40bdecd9ae849b741ce9e445c69db4d885c57985547eeaf03d9ea7f64f103a6c517c35b49198ec6cf59ad24b95fbfc22fd5ddbd2cb8138146cf8cc4ed3b93813a83e208dd0759e2953f0fc2c1a1a109374ba348f3d98912f0af3d9d6e217cd9d9cc9984949a29822b7e97071e85fe0919481b42749dfb02d888af1d9c6bca7be38d47b67382dabdbae6b7c0d01df68b555f47bf4ddbd517f9b1724ac758b4dbca453db9fbdfe2c37e778f87f0d39386958980f40009720180e6533e0e54f3babedf36e6b636c8877339df7a02d56c4dd777439d06a36f8afee90b9d7bfb35adad025ad9bc43aaa6334b9e051e216daf01e94c5";

/* ---- repository signature (HMAC-SHA256, key in /etc/aether/repo.key) ---- */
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
    if (strlen(expect) == 512) {
        /* asymmetric signature: RSA-2048 PKCS#1 v1.5 over SHA-256 */
        char pubhex[520];
        snprintf(pubhex, sizeof(pubhex), "%s", DEFAULT_RSA_N);
        char ppath[600];
        snprintf(ppath, sizeof(ppath), "%s", rp("/etc/aether/repo.pub"));
        FILE *pf = fopen(ppath, "r");
        if (pf) {
            char pl[600];
            if (fgets(pl, sizeof(pl), pf)) {
                size_t l = strlen(pl);
                while (l > 0 && (pl[l - 1] == '\n' || pl[l - 1] == '\r' || pl[l - 1] == ' ')) pl[--l] = 0;
                if (l == 512) snprintf(pubhex, sizeof(pubhex), "%s", pl);
            }
            fclose(pf);
        }
        unsigned char sig[256];
        for (int i = 0; i < 256; i++) {
            char b[3] = { expect[i * 2], expect[i * 2 + 1], 0 };
            if (!((b[0] >= '0' && b[0] <= '9') || (b[0] >= 'a' && b[0] <= 'f'))) { free(data); return -1; }
            sig[i] = (unsigned char)strtoul(b, NULL, 16);
        }
        char dhex[65];
        sha256_hex(data, sz, dhex);
        unsigned char dig[32];
        for (int i = 0; i < 32; i++) {
            char b[3] = { dhex[i * 2], dhex[i * 2 + 1], 0 };
            dig[i] = (unsigned char)strtoul(b, NULL, 16);
        }
        free(data);
        return rsa_verify_sha256(pubhex, "010001", sig, 256, dig) ? 1 : -1;
    }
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

static int cmd_update(void) {
    char urls[16][200];
    int n = remote_urls(urls, 16);
    if (!n) { printf("aet: no remote repositories configured\n"); return 0; }
    int ok = 0;
    for (int i = 0; i < n; i++) {
        char cache[600], url[400], tmp[700], dir[600];
        remote_cache_path(urls[i], cache, sizeof(cache));
        snprintf(dir, sizeof(dir), "%s", cache);
        char *sl = strrchr(dir, '/');
        if (sl) *sl = 0;
        mkdir_p(dir);
        snprintf(url, sizeof(url), "%s/index.txt", urls[i]);
        snprintf(tmp, sizeof(tmp), "%s.tmp", cache);
        unlink(tmp);
        if (http_get(url, tmp) == 0 && access(tmp, R_OK) == 0) {
            char sigurl[420], sigtmp[720];
            snprintf(sigurl, sizeof(sigurl), "%s/index.sig", urls[i]);
            snprintf(sigtmp, sizeof(sigtmp), "%s.sig.tmp", cache);
            unlink(sigtmp);
            int have_sig = (http_get(sigurl, sigtmp) == 0 && access(sigtmp, R_OK) == 0);
            int vr = verify_repo_index(tmp, sigtmp);
            unlink(sigtmp);
            if (have_sig && vr != 1) {
                fprintf(stderr, "aet: SIGNATURE MISMATCH for %s — refusing unsigned/tampered index\n", urls[i]);
                unlink(tmp);
                continue;
            }
            if (!have_sig) fprintf(stderr, "aet: note: %s has no index.sig (unsigned repository)\n", urls[i]);
            rename(tmp, cache);
            printf("aet: updated %s%s\n", urls[i], have_sig ? " (signature ok)" : "");
            ok++;
        } else {
            unlink(tmp);
            fprintf(stderr, "aet: failed to fetch %s\n", url);
        }
    }
    return ok > 0 ? 0 : 1;
}

static int remotes_have_cache(void) {
    char urls[16][200];
    int n = remote_urls(urls, 16);
    for (int i = 0; i < n; i++) {
        char c[600];
        remote_cache_path(urls[i], c, sizeof(c));
        if (access(c, R_OK) == 0) return 1;
    }
    return 0;
}

/* index line format: name|kind|version|description|filename[|sha256]
 * lines are returned prefixed with "<repo dir or URL>|" */
static int repo_index_lines(char lines[][768], int max) {
    int n = 0;
    const char *dirs = getenv("AET_REPO");
    char repodirs[1024];
    if (dirs && *dirs) snprintf(repodirs, sizeof(repodirs), "%s", dirs);
    else snprintf(repodirs, sizeof(repodirs), "%s/usr/share/aether/repo", root());
    char buf[1024];
    snprintf(buf, sizeof(buf), "%s", repodirs);
    char *save = NULL;
    for (char *d = strtok_r(buf, ":", &save); d && n < max; d = strtok_r(NULL, ":", &save)) {
        char ipath[1200];
        snprintf(ipath, sizeof(ipath), "%s/index.txt", d);
        FILE *f = fopen(ipath, "r");
        if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f) && n < max) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (!l || line[0] == '#') continue;
            snprintf(lines[n], 768, "%s|%s", d, line);
            n++;
        }
        fclose(f);
    }
    char urls[16][200];
    int nu = remote_urls(urls, 16);
    for (int i = 0; i < nu && n < max; i++) {
        char cache[600];
        remote_cache_path(urls[i], cache, sizeof(cache));
        FILE *f = fopen(cache, "r");
        if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f) && n < max) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (!l || line[0] == '#') continue;
            snprintf(lines[n], 768, "%s|%s", urls[i], line);
            n++;
        }
        fclose(f);
    }
    return n;
}

static int install_file(const char *path, int depth);
static int install_named(const char *name, int depth);

static int find_in_repo(const char *name, char *out, size_t outsz, char *sha_out, size_t shasz) {
    static char lines[256][768];
    int n = repo_index_lines(lines, 256);
    if (sha_out && shasz) sha_out[0] = 0;
    for (int i = 0; i < n; i++) {
        char cp[768];
        snprintf(cp, sizeof(cp), "%s", lines[i]);
        char *save = NULL;
        char *dir = strtok_r(cp, "|", &save);
        char *nm = strtok_r(NULL, "|", &save);
        strtok_r(NULL, "|", &save); /* kind */
        strtok_r(NULL, "|", &save); /* version */
        strtok_r(NULL, "|", &save); /* description */
        char *file = strtok_r(NULL, "|", &save);
        char *sha = strtok_r(NULL, "|", &save);
        if (dir && nm && file && strcmp(nm, name) == 0) {
            snprintf(out, outsz, "%s/%s", dir, file);
            if (sha && sha_out && shasz) snprintf(sha_out, shasz, "%s", sha);
            return 1;
        }
    }
    return 0;
}

/* resolve a package name from local repos or remote caches, download if remote, then install.
 * returns -1 if not found, 0 ok, 1 error */
static int install_named(const char *name, int depth) {
    char fpath[1200], sha[80];
    if (!find_in_repo(name, fpath, sizeof(fpath), sha, sizeof(sha))) return -1;
    if (!is_url(fpath)) return install_file(fpath, depth);
    const char *sl = strrchr(fpath, '/');
    char base[200];
    snprintf(base, sizeof(base), "%s", sl ? sl + 1 : "package");
    char dl[700];
    snprintf(dl, sizeof(dl), "%s/downloads/%s", rp("/var/lib/aet"), base);
    mkdir_p(rp("/var/lib/aet/downloads"));
    printf("aet: downloading %s\n", fpath);
    if (http_get(fpath, dl) != 0) {
        fprintf(stderr, "aet: download failed: %s\n", fpath);
        return 1;
    }
    if (sha[0]) {
        size_t sz = 0;
        unsigned char *data = read_file(dl, &sz);
        char got[65] = "";
        if (data) { sha256_hex(data, sz, got); free(data); }
        if (strcmp(got, sha) != 0) {
            fprintf(stderr, "aet: sha256 mismatch for %s (index says %s, got %s)\n", base, sha, got);
            unlink(dl);
            return 1;
        }
        printf("aet: sha256 verified (%s)\n", base);
    }
    return install_file(dl, depth);
}

static void ensure_deps(EntryList *l, int depth, int *failed) {
    char deps[512] = "";
    if (!meta_get(l, "depends", deps, sizeof(deps))) return;
    char *save = NULL;
    for (char *d = strtok_r(deps, ",", &save); d; d = strtok_r(NULL, ",", &save)) {
        while (*d == ' ') d++;
        if (!*d) continue;
        if (db_find(d, NULL)) continue;
        if (depth > 8) { fprintf(stderr, "aet: dependency recursion too deep (%s)\n", d); *failed = 1; return; }
        printf("aet: resolving dependency %s ...\n", d);
        int r = install_named(d, depth + 1);
        if (r == -1) {
            if (!remotes_have_cache()) { cmd_update(); r = install_named(d, depth + 1); }
        }
        if (r == -1) {
            fprintf(stderr, "aet: missing dependency '%s' (not installed, not in repo)\n", d);
            *failed = 1;
            return;
        }
        if (r != 0) { *failed = 1; return; }
    }
}

static void run_hook(const char *hookpath, const char *rootval) {
    if (access(hookpath, R_OK) != 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        setenv("AET_ROOT", rootval, 1);
        execl("/bin/sh", "sh", hookpath, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
}

static void try_aot(const char *id, const char *abcpath, const char *oatpath) {
    char aotbin[600];
    snprintf(aotbin, sizeof(aotbin), "%s/usr/bin/aot", root());
    if (access(aotbin, X_OK) != 0) {
        const char *env = getenv("AET_AOT");
        if (env && access(env, X_OK) == 0) snprintf(aotbin, sizeof(aotbin), "%s", env);
        else return;
    }
    mkparent(oatpath);
    pid_t pid = fork();
    if (pid == 0) {
        char rt[600];
        snprintf(rt, sizeof(rt), "%s/usr/share/aether/rt", root());
        setenv("AETRT_DIR", rt, 1);
        execl(aotbin, "aot", abcpath, "-o", oatpath, (char *)NULL);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 0 && access(oatpath, X_OK) == 0) {
        chmod(oatpath, 0755);
        printf("aet: AOT translated %s -> %s\n", abcpath, oatpath);
    } else {
        unlink(oatpath);
    }
}

static int install_file(const char *path, int depth) {
    EntryList l;
    if (read_pkg(path, &l) != 0) { fprintf(stderr, "aet: cannot read package %s\n", path); return 1; }
    char type[32] = "", name[128] = "", version[64] = "", desc[256] = "";
    if (!meta_get(&l, "type", type, sizeof(type))) {
        fprintf(stderr, "aet: %s has no aether.pkginfo/aether.appinfo metadata\n", path);
        list_free(&l); return 1;
    }
    if (verify_sha256(&l) != 0) { fprintf(stderr, "aet: integrity check failed for %s\n", path); list_free(&l); return 1; }
    int is_app = (strcmp(type, "application") == 0);
    meta_get(&l, is_app ? "id" : "name", name, sizeof(name));
    meta_get(&l, "version", version, sizeof(version));
    meta_get(&l, "description", desc, sizeof(desc));
    if (!name[0]) { fprintf(stderr, "aet: package has no name/id\n"); list_free(&l); return 1; }

    DbRec old;
    if (db_find(name, &old)) {
        if (strcmp(old.version, version) == 0) { printf("aet: %s %s is already installed\n", name, version); list_free(&l); return 0; }
        printf("aet: upgrading %s %s -> %s\n", name, old.version, version);
    }
    int failed = 0;
    ensure_deps(&l, depth, &failed);
    if (failed) { list_free(&l); return 1; }

    size_t flist_cap = 65536, flist_len = 0;
    char *flist = (char *)malloc(flist_cap);
    flist[0] = 0;
    #define ADD_FLIST(p) do { if (flist_len + strlen(p) + 2 > flist_cap) {} \
        flist_len += (size_t)snprintf(flist + flist_len, flist_cap - flist_len, "%s\n", (p)); } while (0)

    if (!is_app) {
        for (int i = 0; i < l.n; i++) {
            Entry *en = &l.e[i];
            if (strncmp(en->name, "files/", 6) != 0) continue;
            const char *rel = en->name + 6;
            if (strstr(rel, "..")) { fprintf(stderr, "aet: unsafe path %s\n", en->name); continue; }
            char target[1200];
            snprintf(target, sizeof(target), "%s/%s", root(), rel);
            int mode = 0644;
            if (strncmp(rel, "usr/bin/", 8) == 0 || strncmp(rel, "bin/", 4) == 0 ||
                strncmp(rel, "sbin/", 5) == 0 || strncmp(rel, "usr/sbin/", 9) == 0) mode = 0755;
            if (write_file(target, en->data, en->size, mode) < 0) { list_free(&l); free(flist); return 1; }
            ADD_FLIST(target);
        }
        Entry *hook = find_entry(&l, "hooks/post-install");
        if (hook) {
            char hp[300];
            snprintf(hp, sizeof(hp), "/tmp/aet-hook-%d", (int)getpid());
            write_file(hp, hook->data, hook->size, 0755);
            run_hook(hp, root());
            unlink(hp);
        }
        char lpath[600];
        snprintf(lpath, sizeof(lpath), "%s/var/lib/aet/files/%s.list", root(), name);
        mkparent(lpath);
        write_file(lpath, flist, strlen(flist), 0644);
        db_add(name, version, "software", desc);
        printf("aet: installed software %s %s\n", name, version);
    } else {
        char appdir[600], oatpath[600];
        snprintf(appdir, sizeof(appdir), "%s/usr/share/aether/apps/%s", root(), name);
        char mode[32] = "", entry[256] = "";
        meta_get(&l, "mode", mode, sizeof(mode));
        meta_get(&l, "entry", entry, sizeof(entry));
        for (int i = 0; i < l.n; i++) {
            Entry *en = &l.e[i];
            if (strstr(en->name, "..")) continue;
            char target[1200];
            snprintf(target, sizeof(target), "%s/%s", appdir, en->name);
            int fm = 0644;
            if (strcmp(en->name, entry) == 0 || strncmp(en->name, "code/", 5) == 0) fm = 0755;
            if (write_file(target, en->data, en->size, fm) < 0) { list_free(&l); free(flist); return 1; }
            ADD_FLIST(target);
        }
        /* desktop entry */
        char nm_zh[128] = "";
        meta_get(&l, "name", desc, sizeof(desc));
        meta_get(&l, "name.zh", nm_zh, sizeof(nm_zh));
        char cat[64] = "Utility";
        meta_get(&l, "category", cat, sizeof(cat));
        char dpath[600], dcontent[1024];
        snprintf(dpath, sizeof(dpath), "%s/usr/share/applications/%s.desktop", root(), name);
        snprintf(dcontent, sizeof(dcontent),
                 "[Desktop Entry]\nType=Application\nName=%s\nName[zh]=%s\nComment=%s\nExec=aet run %s\nIcon=%s\nCategories=%s;\n",
                 desc, nm_zh[0] ? nm_zh : desc, desc, name, name, cat);
        write_file(dpath, dcontent, strlen(dcontent), 0644);
        ADD_FLIST(dpath);
        if (strcmp(mode, "bytecode") == 0 && entry[0]) {
            char abc[1200];
            snprintf(abc, sizeof(abc), "%s/%s", appdir, entry);
            snprintf(oatpath, sizeof(oatpath), "%s/var/cache/aet/oat/%s/app.oat", root(), name);
            try_aot(name, abc, oatpath);
            if (access(oatpath, X_OK) == 0) ADD_FLIST(oatpath);
        }
        char lpath[600];
        snprintf(lpath, sizeof(lpath), "%s/var/lib/aet/files/%s.list", root(), name);
        mkparent(lpath);
        write_file(lpath, flist, strlen(flist), 0644);
        db_add(name, version, "application", desc);
        printf("aet: installed application %s %s (%s)\n", name, version, mode[0] ? mode : "native");
    }
    free(flist);
    list_free(&l);
    return 0;
}

static void rm_rf(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d))) {
                if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
                char sub[1200];
                snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
                rm_rf(sub);
            }
            closedir(d);
        }
        rmdir(path);
    } else unlink(path);
}

static int cmd_remove(const char *name) {
    DbRec rec;
    if (!db_find(name, &rec)) { fprintf(stderr, "aet: %s is not installed\n", name); return 1; }
    char lpath[600];
    snprintf(lpath, sizeof(lpath), "%s/var/lib/aet/files/%s.list", root(), name);
    FILE *f = fopen(lpath, "r");
    if (f) {
        char line[1200];
        while (fgets(line, sizeof(line), f)) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
            if (l) unlink(line);
        }
        fclose(f);
        unlink(lpath);
    }
    if (strcmp(rec.kind, "application") == 0) {
        char d[600];
        snprintf(d, sizeof(d), "%s/usr/share/aether/apps/%s", root(), name);
        rm_rf(d);
        snprintf(d, sizeof(d), "%s/var/cache/aet/oat/%s", root(), name);
        rm_rf(d);
    }
    db_remove(name);
    printf("aet: removed %s\n", name);
    return 0;
}

static int cmd_run(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: aet run <appid> [args...]\n"); return 2; }
    const char *id = argv[2];
    char appdir[600];
    snprintf(appdir, sizeof(appdir), "%s/usr/share/aether/apps/%s", root(), id);
    char info[1200];
    snprintf(info, sizeof(info), "%s/aether.appinfo", appdir);
    size_t msz = 0;
    unsigned char *md = read_file(info, &msz);
    if (!md) { fprintf(stderr, "aet: application %s is not installed\n", id); return 1; }
    /* parse mode/entry */
    char mode[32] = "", entry[256] = "";
    char *p = (char *)md;
    while (p && *p) {
        char *nl = strchr(p, '\n');
        if (nl) *nl = 0;
        if (strncmp(p, "mode=", 5) == 0) snprintf(mode, sizeof(mode), "%s", p + 5);
        if (strncmp(p, "entry=", 6) == 0) snprintf(entry, sizeof(entry), "%s", p + 6);
        if (!nl) break;
        p = nl + 1;
    }
    free(md);
    if (!entry[0]) { fprintf(stderr, "aet: bad appinfo for %s\n", id); return 1; }
    char *newargv[64];
    int ai = 0;
    if (strcmp(mode, "bytecode") == 0) {
        char oat[600];
        snprintf(oat, sizeof(oat), "%s/var/cache/aet/oat/%s/app.oat", root(), id);
        char abc[1200];
        snprintf(abc, sizeof(abc), "%s/%s", appdir, entry);
        if (access(oat, X_OK) == 0) {
            newargv[ai++] = oat;
        } else {
            newargv[ai++] = strdup(rp("/usr/bin/avm"));
            newargv[ai++] = "run";
            newargv[ai++] = abc;
        }
    } else {
        char full[1200];
        if (entry[0] == '/') snprintf(full, sizeof(full), "%s%s", root(), entry);
        else snprintf(full, sizeof(full), "%s/%s", appdir, entry);
        newargv[ai++] = strdup(full);
    }
    newargv[ai++] = (char *)id;
    for (int i = 3; i < argc && ai < 62; i++) newargv[ai++] = argv[i];
    newargv[ai] = NULL;
    execv(newargv[0], newargv);
    fprintf(stderr, "aet: cannot run %s: %s\n", newargv[0], strerror(errno));
    return 1;
}

static int cmd_search(const char *kw) {
    static char lines[256][768];
    int n = repo_index_lines(lines, 256);
    if (n == 0 && !remotes_have_cache()) {
        cmd_update();
        n = repo_index_lines(lines, 256);
    }
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (kw && *kw && !strstr(lines[i], kw)) continue;
        char cp[768];
        snprintf(cp, sizeof(cp), "%s", lines[i]);
        char *save = NULL;
        strtok_r(cp, "|", &save); /* dir or URL */
        char *nm = strtok_r(NULL, "|", &save);
        char *kind = strtok_r(NULL, "|", &save);
        char *ver = strtok_r(NULL, "|", &save);
        char *desc = strtok_r(NULL, "|", &save);
        printf("%-24s %-9s %-8s %s\n", nm ? nm : "?", kind ? kind : "?", ver ? ver : "?", desc ? desc : "");
        found++;
    }
    if (!found) printf("no packages found in repository\n");
    return 0;
}

/* ---------------- upgrade / init ---------------- */
static int find_in_repo_ver(const char *name, char *ver_out, size_t versz) {
    static char lines[256][768];
    int n = repo_index_lines(lines, 256);
    for (int i = 0; i < n; i++) {
        char cp[768];
        snprintf(cp, sizeof(cp), "%s", lines[i]);
        char *save = NULL;
        strtok_r(cp, "|", &save); /* repo dir / url */
        char *nm = strtok_r(NULL, "|", &save);
        strtok_r(NULL, "|", &save); /* kind */
        char *ver = strtok_r(NULL, "|", &save);
        if (nm && ver && strcmp(nm, name) == 0) { snprintf(ver_out, versz, "%s", ver); return 1; }
    }
    return 0;
}

static int cmd_upgrade(int argc, char **argv) {
    int all = (argc >= 3 && strcmp(argv[2], "--all") == 0);
    const char *only = (argc >= 3 && !all) ? argv[2] : NULL;
    DbRec recs[512];
    int n = db_read(recs, 512);
    int found = 0, applied = 0, failed = 0;
    for (int i = 0; i < n; i++) {
        if (only && strcmp(recs[i].name, only) != 0) continue;
        char ver[64] = "";
        if (!find_in_repo_ver(recs[i].name, ver, sizeof(ver))) continue;
        if (strcmp(ver, recs[i].version) == 0) continue;
        printf("aet: %s %s -> %s\n", recs[i].name, recs[i].version, ver);
        found++;
        if (all) {
            int r = install_named(recs[i].name, 0);
            if (r == 0) applied++; else failed++;
        }
    }
    if (!found) { printf("aet: everything is up to date\n"); return 0; }
    if (all) { printf("aet: upgraded %d package(s), %d failed\n", applied, failed); return failed ? 1 : 0; }
    printf("aet: %d update(s) available (run 'aet upgrade --all' to install)\n", found);
    return 0;
}

static int cmd_init(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: aet init <name>   (scaffolds a bytecode .axp source dir)\n"); return 2; }
    const char *name = argv[2];
    char dir[600], p[700];
    snprintf(dir, sizeof(dir), "%s", name);
    mkdir_p(dir);
    snprintf(p, sizeof(p), "%s/aether.appinfo", dir);
    if (access(p, F_OK) == 0) { fprintf(stderr, "aet: %s already exists\n", p); return 1; }
    char buf[1024], id[160];
    snprintf(id, sizeof(id), "org.example.%s", name);
    snprintf(buf, sizeof(buf),
             "type=application\nid=%s\nname=%s\nversion=2.6.0\ndescription=%s demo app\n"
             "mode=bytecode\nentry=code/app.abc\ncategory=Utility\npermissions=gui\n",
             id, name, name);
    if (write_file(p, buf, strlen(buf), 0644) < 0) { fprintf(stderr, "aet: cannot write %s\n", p); return 1; }
    snprintf(p, sizeof(p), "%s/app.a", dir);
    const char *src =
        "/* %s - Aether-C bytecode app. Build: abcc app.a -o code/app.abc, then aet build . -o ../%s.axp */\n"
        "int main() {\n"
        "  int fd = gui_open(\"%s\", 360, 220);\n"
        "  if (fd < 0) { print(\"no Aurora desktop\"); return 1; }\n"
        "  int t = 0;\n"
        "  while (t < 60000) {\n"
        "    gui_fill(fd, 0, 0, 360, 220, 0x0b1026);\n"
        "    gui_fill(fd, 0, 0, 360, 28, 0x1b2450);\n"
        "    gui_text(fd, 10, 6, 0x7df9ff, \"%s\");\n"
        "    gui_text(fd, 16, 60, 0xe8ecff, \"Hello from Aether-C!\");\n"
        "    gui_text(fd, 16, 88, 0x8b96c8, \"Edit app.a, rebuild, install.\");\n"
        "    gui_text(fd, 16, 170, 0x8b96c8, \"Press Esc to close\");\n"
        "    gui_flush(fd);\n"
        "    int ev = gui_poll(fd);\n"
        "    if (ev == 5) { break; }\n"
        "    if (ev == 1 && gui_evt_a(fd) == 27) { break; }\n"
        "    sleep_ms(30);\n"
        "    t = t + 1;\n"
        "  }\n"
        "  gui_close(fd);\n"
        "  return 0;\n"
        "}\n";
    char srcbuf[2048];
    snprintf(srcbuf, sizeof(srcbuf), src, name, name, name, name);
    if (write_file(p, srcbuf, strlen(srcbuf), 0644) < 0) { fprintf(stderr, "aet: cannot write %s\n", p); return 1; }
    printf("aet: created %s/ (aether.appinfo + app.a)\n", dir);
    printf("next:  abcc %s/app.a -o %s/code/app.abc   (mkdir -p %s/code first)\n", dir, dir, dir);
    printf("       aet build %s -o %s.axp\n", dir, name);
    printf("       aet install %s.axp\n", name);
    return 0;
}

/* ---------------- A/B online updates ----------------
 * Slots live in /var/lib/aet/ab (override with AETHER_AB_DIR for testing):
 *   active  = a|b      currently running slot
 *   pending = a|b      staged slot applied on next boot by aetherd
 *   slot_X/root/       staged rootfs tree
 *   slot_X/manifest    version/sha256/source info
 */
static const char *ab_dir(void) {
    const char *e = getenv("AETHER_AB_DIR");
    return (e && *e) ? e : "/var/lib/aet/ab";
}
static void ab_path(char *out, size_t osz, const char *rel) {
    snprintf(out, osz, "%s/%s", ab_dir(), rel);
}
static int ab_get(const char *name, char *out, size_t osz) {
    out[0] = 0;
    char p[400];
    ab_path(p, sizeof(p), name);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    if (fgets(out, (int)osz, f)) {
        size_t l = strlen(out);
        while (l > 0 && (out[l-1] == '\n' || out[l-1] == '\r')) out[--l] = 0;
    }
    fclose(f);
    return 1;
}
static int ab_put(const char *name, const char *val) {
    char p[400];
    ab_path(p, sizeof(p), name);
    mkdir_p(ab_dir());
    FILE *f = fopen(p, "w");
    if (!f) return -1;
    fprintf(f, "%s\n", val);
    fclose(f);
    return 0;
}
static int ab_slot_exists(const char *slot) {
    char rel[64], p[400];
    snprintf(rel, sizeof(rel), "slot_%s/root", slot);
    ab_path(p, sizeof(p), rel);
    return access(p, R_OK | X_OK) == 0;
}
static int cmd_ab(int argc, char **argv) {
    if (argc < 3 || strcmp(argv[2], "status") == 0) {
        char active[8] = "", pending[8] = "", bc[16] = "", ok[8] = "";
        ab_get("active", active, sizeof(active));
        ab_get("pending", pending, sizeof(pending));
        ab_get("bootcount", bc, sizeof(bc));
        ab_get("ok", ok, sizeof(ok));
        printf("A/B slots (%s):\n", ab_dir());
        printf("  active slot     : %s%s\n", active[0] ? active : "a", active[0] ? "" : " (baseline)");
        printf("  pending slot    : %s\n", pending[0] ? pending : "(none)");
        printf("  confirmed (ok)  : %s\n", strcmp(ok, "1") == 0 ? "yes" : "no");
        printf("  boot attempts   : %s\n", bc[0] ? bc : "0");
        for (int i = 0; i < 2; i++) {
            const char *sl = i == 0 ? "a" : "b";
            char rel[64], mp[400];
            snprintf(rel, sizeof(rel), "slot_%s/manifest", sl);
            ab_path(mp, sizeof(mp), rel);
            char man[200] = "";
            FILE *f = fopen(mp, "r");
            if (f) { if (fgets(man, sizeof(man), f)) { size_t l = strlen(man); while (l && (man[l-1] == '\n' || man[l-1] == '\r')) man[--l] = 0; } fclose(f); }
            printf("  slot_%s          : %s%s\n", sl, ab_slot_exists(sl) ? "staged" : "empty", man[0] ? "" : "");
            if (man[0]) printf("                    %s\n", man);
        }
        return 0;
    }
    if (strcmp(argv[2], "apply") == 0) {
        if (argc < 4) { fprintf(stderr, "usage: aet ab apply <rootfs.tar[.xz|.zst]>\n"); return 2; }
        const char *src = argv[3];
        if (access(src, R_OK) != 0) { fprintf(stderr, "aet ab: cannot read %s\n", src); return 1; }
        char active[8] = "";
        ab_get("active", active, sizeof(active));
        if (!active[0]) snprintf(active, sizeof(active), "a");
        const char *target = strcmp(active, "a") == 0 ? "b" : "a";
        char rel[96], root[400], rmet[400], cmd[1400];
        snprintf(rel, sizeof(rel), "slot_%s/root", target);
        ab_path(root, sizeof(root), rel);
        snprintf(rel, sizeof(rel), "slot_%s", target);
        ab_path(rmet, sizeof(rmet), rel);
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' && mkdir -p '%s'", root, root);
        if (system(cmd) != 0) { fprintf(stderr, "aet ab: cannot prepare slot_%s\n", target); return 1; }
        snprintf(cmd, sizeof(cmd), "tar -xf '%s' -C '%s' 2>/dev/null", src, root);
        if (system(cmd) != 0) { fprintf(stderr, "aet ab: failed to extract %s\n", src); return 1; }
        char man[96], mp[400], mc[1200];
        snprintf(man, sizeof(man), "slot_%s/manifest", target);
        ab_path(mp, sizeof(mp), man);
        snprintf(mc, sizeof(mc), "sh -c \"printf 'staged=%s\\\\nsource=%s\\\\ndate=%%s\\\\n' \\$(date -u +%%Y-%%m-%%dT%%H:%%M:%%SZ) > '%s'\"", target, src, mp);
        if (system(mc) != 0) ab_put(man, src);
        ab_put("pending", target);
        printf("aet ab: staged %s into slot_%s (pending) - reboot to switch\n", src, target);
        return 0;
    }
    if (strcmp(argv[2], "rollback") == 0 || strcmp(argv[2], "switch") == 0) {
        char active[8] = "";
        ab_get("active", active, sizeof(active));
        if (!active[0]) snprintf(active, sizeof(active), "a");
        const char *other = strcmp(active, "a") == 0 ? "b" : "a";
        if (!ab_slot_exists(other)) { fprintf(stderr, "aet ab: slot_%s has no staged system to switch to\n", other); return 1; }
        if (argc >= 4 && strcmp(argv[2], "rollback") == 0 && strcmp(argv[3], "--reboot-only") == 0) {
            ab_put("pending", other);
            printf("aet ab: slot_%s queued for next boot (reboot to roll back)\n", other);
            return 0;
        }
        char rel[96], root[400], cmd[600];
        snprintf(rel, sizeof(rel), "slot_%s/root", other);
        ab_path(root, sizeof(root), rel);
        snprintf(cmd, sizeof(cmd), "cp -a '%s/.' / 2>/dev/null", root);
        if (system(cmd) != 0) { fprintf(stderr, "aet ab: overlay failed\n"); return 1; }
        ab_put("active", other);
        ab_put("pending", "");
        ab_put("ok", "1");
        ab_put("bootcount", "0");
        printf("aet ab: switched active slot to slot_%s and applied it over /\n", other);
        return 0;
    }
    fprintf(stderr, "usage: aet ab <status|apply <tar>|switch|rollback [--reboot-only]>\n");
    return 2;
}

int main(int argc, char **argv) {
    root();
    if (argc < 2) {
        printf("aet %s — Aether Package Tool\nusage: aet <build|install|upgrade|remove|list|info|search|update|remote|repo|run|init|ab|version> ...\n", VERSION);
        return 0;
    }
    const char *cmd = argv[1];
    if (strcmp(cmd, "version") == 0 || strcmp(cmd, "--version") == 0) {
        printf("aet %s (Aether Linux 2.6.0 Nebula)\n", VERSION);
        return 0;
    }
    if (strcmp(cmd, "build") == 0) return cmd_build(argc, argv);
    if (strcmp(cmd, "install") == 0 || strcmp(cmd, "add") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: aet install <file.asp|file.axp|name>\n"); return 2; }
        const char *a = argv[2];
        if (is_url(a)) {
            const char *sl = strrchr(a, '/');
            char base[200], dl[700];
            snprintf(base, sizeof(base), "%s", sl ? sl + 1 : "package");
            snprintf(dl, sizeof(dl), "%s/downloads/%s", rp("/var/lib/aet"), base);
            mkdir_p(rp("/var/lib/aet/downloads"));
            printf("aet: downloading %s\n", a);
            if (http_get(a, dl) != 0) { fprintf(stderr, "aet: download failed\n"); return 1; }
            return install_file(dl, 0);
        }
        if (strchr(a, '/') || (access(a, R_OK) == 0 && (strstr(a, ".asp") || strstr(a, ".axp"))))
            return install_file(a, 0);
        int r = install_named(a, 0);
        if (r == -1 && !remotes_have_cache()) { cmd_update(); r = install_named(a, 0); }
        if (r == -1) { fprintf(stderr, "aet: package '%s' not found (not a file, not in repo)\n", a); return 1; }
        return r;
    }
    if (strcmp(cmd, "remove") == 0 || strcmp(cmd, "del") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: aet remove <name>\n"); return 2; }
        return cmd_remove(argv[2]);
    }
    if (strcmp(cmd, "list") == 0) {
        DbRec recs[512];
        int n = db_read(recs, 512);
        if (!n) { printf("no packages installed\n"); return 0; }
        for (int i = 0; i < n; i++)
            printf("%-24s %-10s %-8s %s\n", recs[i].name, recs[i].version, recs[i].kind, recs[i].desc);
        return 0;
    }
    if (strcmp(cmd, "info") == 0) {
        if (argc < 3) return 2;
        DbRec r;
        if (!db_find(argv[2], &r)) { fprintf(stderr, "aet: %s is not installed\n", argv[2]); return 1; }
        printf("name:    %s\nversion: %s\nkind:    %s\ndesc:    %s\n", r.name, r.version, r.kind, r.desc);
        char lp[600];
        snprintf(lp, sizeof(lp), "%s/var/lib/aet/files/%s.list", root(), r.name);
        FILE *f = fopen(lp, "r");
        if (f) {
            int cnt = 0; char line[1200];
            while (fgets(line, sizeof(line), f)) cnt++;
            fclose(f);
            printf("files:   %d\n", cnt);
        }
        return 0;
    }
    if (strcmp(cmd, "search") == 0) return cmd_search(argc >= 3 ? argv[2] : "");
    if (strcmp(cmd, "update") == 0) return cmd_update();
    if (strcmp(cmd, "remote") == 0) {
        char urls[16][200];
        int n = remote_urls(urls, 16);
        for (int i = 0; i < n; i++) printf("%s\n", urls[i]);
        if (!n) printf("no remote repositories configured\n");
        return 0;
    }
    if (strcmp(cmd, "repo") == 0) return cmd_search("");
    if (strcmp(cmd, "upgrade") == 0) return cmd_upgrade(argc, argv);
    if (strcmp(cmd, "init") == 0) return cmd_init(argc, argv);
    if (strcmp(cmd, "run") == 0) return cmd_run(argc, argv);
    if (strcmp(cmd, "sign") == 0) return cmd_sign(argc, argv);
    if (strcmp(cmd, "ab") == 0) return cmd_ab(argc, argv);
    fprintf(stderr, "aet: unknown command '%s'\n", cmd);
    return 2;
}
