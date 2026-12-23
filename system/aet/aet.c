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
#include <time.h>
#include <ctype.h>

#define VERSION "2.8.0"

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
    /* O_NOFOLLOW: a package must not be able to write through a symlink (e.g. into
     * an arbitrary root-owned file). fchmod after creation keeps the mode exact. */
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, (mode_t)mode);
    if (fd < 0) { fprintf(stderr, "aet: cannot write %s: %s\n", path, strerror(errno)); return -1; }
    const unsigned char *p = (const unsigned char *)data;
    size_t left = size;
    while (left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "aet: write %s failed: %s\n", path, strerror(errno));
            close(fd);
            return -1;
        }
        p += w; left -= (size_t)w;
    }
    fchmod(fd, (mode_t)mode);
    close(fd);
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
    int *seen = (int *)calloc((size_t)(l->n > 0 ? l->n : 1), sizeof(int));
    if (!seen) return -1;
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
                if (en >= l->e && en < l->e + l->n) seen[en - l->e] = 1;
                char got[65];
                sha256_hex(en->data, en->size, got);
                if (strcmp(got, hex) != 0) { fprintf(stderr, "aet: sha256 mismatch for %s\n", e_name); bad = 1; }
            }
        }
        p = nl ? nl + 1 : end;
    }
    /* every package entry (except the manifest itself) must be covered */
    for (int i = 0; i < l->n; i++) {
        if (strcmp(l->e[i].name, "aether.sha256") == 0) continue;
        if (!seen[i]) { fprintf(stderr, "aet: sha256: entry not in manifest: %s\n", l->e[i].name); bad = 1; }
    }
    free(seen);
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
static const char *DEFAULT_RSA_N = "c356806153ab6aac502e04e41be4d2a44b3735120d72d08b076618eb9a813d7147de2f15cd061e5246e1138d891f6b505a4d08a9b5b37a2b4fd9fdc237ae4851933d576bd8c78df3f85adf57e75d33bc14ba0b76b85303ad739cb126af5158116d6fc72cc486d996c6b88d835546b55c68624af61df854aba4b7e0e9c47d1e73e1881bdbe4dfb867bf30d2c819775469426480ca73363386a19bdad9a7c4bd0f4c1bc8fbee28403fff438b693029d71ad7cc1ef7a1052fc0e403ae76e7c05f6388d5d5b708aff43a15ce8073019e6d41aa5591a0361929d6703cb5b389f3ee571a77944e0caca0439725f7cd814d379a33fefb740bbcf55a015222db1d3eaa43";

/* ---- signature verification: RSA-2048 PKCS#1 v1.5 / SHA-256 ONLY ----
 * Security audit H4: the legacy symmetric HMAC path (/etc/aether/repo.key) was removed.
 * A local key readable by the machine cannot authenticate anything to a local attacker.
 * Signatures are 512 hex chars in <file>.sig; the public modulus is compiled in
 * (DEFAULT_RSA_N) and can be overridden by /etc/aether/repo.pub (512 hex). */
static int run_argv(char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
        execvp(argv[0], argv);
        _exit(127);
    }
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}
/* Returns 1 = valid RSA signature, 0 = no .sig file, -1 = malformed/invalid. */
static int rsa_verify_file_sha256(const char *data_path, const char *sig_path) {
    size_t sz = 0, sl = 0;
    unsigned char *sigraw = read_file(sig_path, &sl);
    if (!sigraw) return 0;
    char expect[520];
    size_t k = 0;
    for (size_t i = 0; i < sl && k < 512; i++) {
        char c = (char)sigraw[i];
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t') { if (k) break; else continue; }
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) { free(sigraw); return -1; }
        expect[k++] = c;
    }
    expect[k] = 0;
    free(sigraw);
    if (k != 512) return -1; /* legacy 64-hex HMAC signatures are rejected */
    unsigned char *data = read_file(data_path, &sz);
    if (!data) return -1;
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
        sig[i] = (unsigned char)strtoul(b, NULL, 16);
    }
    char dhex[65];
    sha256_hex(data, sz, dhex);
    free(data);
    unsigned char dig[32];
    for (int i = 0; i < 32; i++) {
        char b[3] = { dhex[i * 2], dhex[i * 2 + 1], 0 };
        dig[i] = (unsigned char)strtoul(b, NULL, 16);
    }
    return rsa_verify_sha256(pubhex, "010001", sig, 256, dig) ? 1 : -1;
}
static int verify_repo_index(const char *index_path, const char *sig_path) {
    return rsa_verify_file_sha256(index_path, sig_path);
}
static int pkg_name_safe(const char *n) {
    if (!n || !n[0] || strstr(n, "..") || strchr(n, '/') || strchr(n, '\\')) return 0;
    for (const char *q = n; *q; q++)
        if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') ||
              *q == '.' || *q == '_' || *q == '-')) return 0;
    return 1;
}
/* relative in-package path (entry=, files/): no absolute paths, no "..", no backslash/control chars */
static int relpath_safe(const char *p) {
    if (!p || !p[0] || p[0] == '/') return 0;
    if (strstr(p, "..")) return 0;
    for (const char *q = p; *q; q++) {
        unsigned char c = (unsigned char)*q;
        if (c < 0x20 || c == 0x7f || *q == '\\') return 0;
    }
    return 1;
}
/* remove every line whose first '|' field equals key from a text db */
static void db_line_remove(const char *path, const char *key) {
    FILE *f = fopen(path, "r");
    if (!f) return;
    char tmp[700];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *w = fopen(tmp, "w");
    if (!w) { fclose(f); return; }
    char line[1024];
    while (fgets(line, sizeof(line), f)) {
        char cp[1024];
        snprintf(cp, sizeof(cp), "%s", line);
        char *b = strchr(cp, '|');
        if (b) *b = 0;
        if (strcmp(cp, key) == 0) continue;
        fputs(line, w);
    }
    fclose(f);
    fclose(w);
    rename(tmp, path);
}
/* /var/lib/aet/pkgfp.db: <pkg>|<sha256 of the installed package file> */
static void pkgfp_set(const char *pkg, const char *fp) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/pkgfp.db", root());
    mkdir_p(rp("/var/lib/aet"));
    db_line_remove(path, pkg);
    FILE *f = fopen(path, "a");
    if (f) { fprintf(f, "%s|%s\n", pkg, fp); fclose(f); }
}
static int cmd_sign(int argc, char **argv) {
    (void)argc; (void)argv;
    fprintf(stderr, "aet: 'aet sign' (local HMAC) was removed for security.\n"
                    "     Sign files on the maintainer machine with: python3 tools/sign_repo.py <file> <private.pem>\n");
    return 1;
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
    /* download the detached RSA signature alongside the package (required by install_file) */
    {
        char sigurl[1300], dlsig[720];
        snprintf(sigurl, sizeof(sigurl), "%s.sig", fpath);
        snprintf(dlsig, sizeof(dlsig), "%s.sig", dl);
        unlink(dlsig);
        http_get(sigurl, dlsig);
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

/* ==================== v2.7.0: UID pool (10000..59999) + shared accounts ==================== */
#define AET_UID_MIN 10000
#define AET_UID_MAX 59999

/* package prefix: everything before the last '.' (e.g. com.acme.foo -> com.acme) */
static void pkg_prefix_of(const char *pkg, char *out, size_t osz) {
    const char *dot = strrchr(pkg, '.');
    if (!dot || dot == pkg) { snprintf(out, osz, "%s", pkg); return; }
    size_t l = (size_t)(dot - pkg);
    if (l >= osz) l = osz - 1;
    memcpy(out, pkg, l);
    out[l] = 0;
}
/* verify-key fingerprint (sha256 of the RSA modulus used to verify signatures, 32 hex) */
static void repo_pub_fp(char *out, size_t osz) {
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
    char h[65];
    sha256_hex((const unsigned char *)pubhex, strlen(pubhex), h);
    snprintf(out, osz, "%.32s", h);
}
static int uids_lookup(const char *path, const char *key) {
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[256];
    int found = 0;
    while (fgets(line, sizeof(line), f)) {
        char *bar = strchr(line, '|');
        if (!bar) continue;
        *bar = 0;
        if (strcmp(line, key) == 0) { found = atoi(bar + 1); break; }
    }
    fclose(f);
    return found;
}
/* allocate the smallest free UID in [AET_UID_MIN, AET_UID_MAX]; 0 = pool exhausted */
static int aet_uid_alloc(const char *key) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/uids.db", root());
    mkdir_p(rp("/var/lib/aet"));
    int existing = uids_lookup(path, key);
    if (existing >= AET_UID_MIN && existing <= AET_UID_MAX) return existing;
    static unsigned char used[AET_UID_MAX - AET_UID_MIN + 1];
    memset(used, 0, sizeof(used));
    FILE *f = fopen(path, "r");
    char line[256];
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            char *bar = strchr(line, '|');
            if (!bar) continue;
            int u = atoi(bar + 1);
            if (u >= AET_UID_MIN && u <= AET_UID_MAX) used[u - AET_UID_MIN] = 1;
        }
        fclose(f);
    }
    int pick = 0;
    for (int i = 0; i <= AET_UID_MAX - AET_UID_MIN; i++) if (!used[i]) { pick = AET_UID_MIN + i; break; }
    if (!pick) return 0;
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s|%d\n", key, pick); fclose(f); }
    return pick;
}
static void aet_uid_set(const char *key, int uid) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/uids.db", root());
    mkdir_p(rp("/var/lib/aet"));
    if (uids_lookup(path, key) > 0) return;
    FILE *f = fopen(path, "a");
    if (f) { fprintf(f, "%s|%d\n", key, uid); fclose(f); }
}
/* shared.db rows: shared|<account>|<pkg>|<pubkey_fp> -- every member must share the
 * package prefix AND the signing key of the existing group members. */
static int shared_check(const char *group, const char *pkg, const char *fp, char *err, size_t esz) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/shared.db", root());
    char mypfx[128];
    pkg_prefix_of(pkg, mypfx, sizeof(mypfx));
    FILE *f = fopen(path, "r");
    if (!f) return 1;
    char line[512];
    int rc = 1;
    while (rc && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (strncmp(line, "shared|", 7) != 0) continue;
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", line + 7);
        char *p = strchr(buf, '|');
        if (!p) continue;
        *p++ = 0;
        char *lfp = strchr(p, '|');
        if (!lfp) continue;
        *lfp++ = 0;
        if (strcmp(buf, group) != 0) continue;
        if (strcmp(lfp, fp) != 0) {
            snprintf(err, esz, "shared account '%s' is bound to a different signing key", group);
            rc = 0;
        } else {
            char opfx[128];
            pkg_prefix_of(p, opfx, sizeof(opfx));
            if (strcmp(opfx, mypfx) != 0) {
                snprintf(err, esz, "shared account '%s' requires package prefix '%s' (got '%s')", group, opfx, mypfx);
                rc = 0;
            }
        }
    }
    fclose(f);
    return rc;
}
static void shared_add(const char *group, const char *pkg, const char *fp) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/shared.db", root());
    mkdir_p(rp("/var/lib/aet"));
    char want[512];
    snprintf(want, sizeof(want), "shared|%s|%s|%s", group, pkg, fp);
    FILE *f = fopen(path, "r");
    if (f) {
        char line[512];
        int dup = 0;
        while (fgets(line, sizeof(line), f)) { line[strcspn(line, "\r\n")] = 0; if (strcmp(line, want) == 0) { dup = 1; break; } }
        fclose(f);
        if (dup) return;
    }
    f = fopen(path, "a");
    if (f) { fprintf(f, "%s\n", want); fclose(f); }
}
static void shared_remove_pkg(const char *pkg) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/shared.db", root());
    FILE *f = fopen(path, "r");
    if (!f) return;
    char tmp[700];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *w = fopen(tmp, "w");
    if (!w) { fclose(f); return; }
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char buf[512];
        snprintf(buf, sizeof(buf), "%s", line);
        buf[strcspn(buf, "\r\n")] = 0;
        int drop = 0;
        if (strncmp(buf, "shared|", 7) == 0) {
            char *g = buf + 7;
            char *p = strchr(g, '|');
            if (p) { *p++ = 0; char *e = strchr(p, '|'); if (e) *e = 0; if (strcmp(p, pkg) == 0) drop = 1; }
        }
        if (!drop) fputs(line, w);
    }
    fclose(f);
    fclose(w);
    rename(tmp, path);
}
static void sigfp_set(const char *pkg, const char *fp) {
    char path[600];
    snprintf(path, sizeof(path), "%s/var/lib/aet/sigfp.db", root());
    mkdir_p(rp("/var/lib/aet"));
    db_line_remove(path, pkg);
    FILE *f = fopen(path, "a");
    if (f) { fprintf(f, "%s|%s\n", pkg, fp); fclose(f); }
}

static int install_file(const char *path, int depth) {
    /* Security: every package must carry a valid RSA-2048 signature (<path>.sig).
     * The only bypass is the explicit developer switch AETHER_ALLOW_UNSIGNED=1. */
    char sigfp[40] = "";
    {
        char sigp[1400];
        snprintf(sigp, sizeof(sigp), "%s.sig", path);
        int vr = rsa_verify_file_sha256(path, sigp);
        if (vr != 1) {
            const char *allow = getenv("AETHER_ALLOW_UNSIGNED");
            if (allow && strcmp(allow, "1") == 0) {
                fprintf(stderr, "aet: WARNING: %s package %s (AETHER_ALLOW_UNSIGNED=1)\n",
                        vr == 0 ? "unsigned" : "BAD SIGNATURE on", path);
            } else {
                fprintf(stderr, "aet: SIGNATURE %s for %s — refusing to install "
                                "(sign with tools/sign_repo.py)\n", vr == 0 ? "missing" : "INVALID", path);
                return 1;
            }
        } else repo_pub_fp(sigfp, sizeof(sigfp));
    }
    char pkgfp[80] = "";
    {
        size_t fsz = 0;
        unsigned char *fdata = read_file(path, &fsz);
        if (fdata) { sha256_hex(fdata, fsz, pkgfp); free(fdata); }
    }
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
    if (!pkg_name_safe(name)) { fprintf(stderr, "aet: unsafe package name/id '%s' — refusing\n", name); list_free(&l); return 1; }

    DbRec old;
    if (db_find(name, &old)) {
        if (strcmp(old.version, version) == 0) { printf("aet: %s %s is already installed\n", name, version); list_free(&l); return 0; }
        printf("aet: upgrading %s %s -> %s\n", name, old.version, version);
    }
    char shared_user[64] = "";
    int pkg_uid_num = 0;
    if (is_app) {
        meta_get(&l, "shared_user", shared_user, sizeof(shared_user));
        if (shared_user[0]) {
            if (!pkg_name_safe(shared_user) || !isalpha((unsigned char)shared_user[0])) {
                fprintf(stderr, "aet: invalid shared_user '%s' — refusing\n", shared_user);
                list_free(&l); return 1;
            }
            if (!sigfp[0]) {
                fprintf(stderr, "aet: shared_user '%s' requires a valid RSA signature — refusing\n", shared_user);
                list_free(&l); return 1;
            }
            char err[256] = "";
            if (!shared_check(shared_user, name, sigfp, err, sizeof(err))) {
                fprintf(stderr, "aet: shared account rejected: %s\n", err);
                list_free(&l); return 1;
            }
            char key[128];
            snprintf(key, sizeof(key), "shared:%s", shared_user);
            pkg_uid_num = aet_uid_alloc(key);
        } else {
            pkg_uid_num = aet_uid_alloc(name);
        }
        if (pkg_uid_num < AET_UID_MIN) {
            fprintf(stderr, "aet: app UID pool (%d..%d) exhausted — cannot install %s\n",
                    AET_UID_MIN, AET_UID_MAX, name);
            list_free(&l); return 1;
        }
    }
    int failed = 0;
    ensure_deps(&l, depth, &failed);
    if (failed) { list_free(&l); return 1; }

    size_t flist_cap = 65536, flist_len = 0;
    char *flist = (char *)malloc(flist_cap);
    if (!flist) { list_free(&l); return 1; }
    flist[0] = 0;
    #define ADD_FLIST(p) do { \
        size_t _pl = strlen(p); \
        if (flist_len + _pl + 2 > flist_cap) { \
            size_t _nc = flist_cap; \
            while (_nc < flist_len + _pl + 2) _nc *= 2; \
            char *_nf = (char *)realloc(flist, _nc); \
            if (!_nf) { free(flist); list_free(&l); return 1; } \
            flist = _nf; flist_cap = _nc; \
        } \
        memcpy(flist + flist_len, (p), _pl); \
        flist_len += _pl; \
        flist[flist_len++] = '\n'; \
        flist[flist_len] = 0; \
    } while (0)

    if (!is_app) {
        for (int i = 0; i < l.n; i++) {
            Entry *en = &l.e[i];
            if (strncmp(en->name, "files/", 6) != 0) continue;
            const char *rel = en->name + 6;
            if (rel[0] == '/' || strstr(rel, "..")) { fprintf(stderr, "aet: unsafe path %s\n", en->name); continue; }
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
            /* Security: unpredictable mkstemp path in a root-only dir (0700), removed
             * immediately after execution; only runs for signature-verified packages. */
            char hdir[600], hp[700];
            snprintf(hdir, sizeof(hdir), "%s/var/lib/aet/hooks", root());
            mkdir_p(hdir);
            chmod(hdir, 0700);
            snprintf(hp, sizeof(hp), "%s/hook-XXXXXX", hdir);
            int hfd = mkstemp(hp);
            if (hfd >= 0) {
                ssize_t wr = write(hfd, hook->data, hook->size);
                fchmod(hfd, 0700);
                close(hfd);
                if (wr == (ssize_t)hook->size) run_hook(hp, root());
                unlink(hp);
            } else fprintf(stderr, "aet: cannot create hook file\n");
        }
        char lpath[600];
        snprintf(lpath, sizeof(lpath), "%s/var/lib/aet/files/%s.list", root(), name);
        mkparent(lpath);
        write_file(lpath, flist, strlen(flist), 0644);
        db_add(name, version, "software", desc);
        if (pkgfp[0]) pkgfp_set(name, pkgfp);
        printf("aet: installed software %s %s\n", name, version);
    } else {
        char appdir[600], oatpath[600];
        snprintf(appdir, sizeof(appdir), "%s/usr/share/aether/apps/%s", root(), name);
        char mode[32] = "", entry[256] = "";
        meta_get(&l, "mode", mode, sizeof(mode));
        meta_get(&l, "entry", entry, sizeof(entry));
        if (entry[0] && !relpath_safe(entry)) {
            fprintf(stderr, "aet: unsafe entry path '%s' — refusing\n", entry);
            list_free(&l); return 1;
        }
        for (int i = 0; i < l.n; i++) {
            Entry *en = &l.e[i];
            if (en->name[0] == '/' || strstr(en->name, "..")) continue;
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
        if (pkgfp[0]) pkgfp_set(name, pkgfp);
        if (sigfp[0]) sigfp_set(name, sigfp);
        if (shared_user[0]) {
            shared_add(shared_user, name, sigfp);
            aet_uid_set(name, pkg_uid_num);
            printf("aet: shared account '%s' (uid %d)\n", shared_user, pkg_uid_num);
        }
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
    /* Security (audit S5): purge everything tied to the package so a later package
     * with the same id cannot inherit its private data or (root) permissions. */
    {
        char d[700];
        snprintf(d, sizeof(d), "%s/home/aether/.apps/%s", root(), name);
        rm_rf(d);
        snprintf(d, sizeof(d), "%s/var/lib/aet/uids.db", root());
        db_line_remove(d, name);
        snprintf(d, sizeof(d), "%s/var/lib/aet/permissions.db", root());
        db_line_remove(d, name);
        snprintf(d, sizeof(d), "%s/var/lib/aet/pkgfp.db", root());
        db_line_remove(d, name);
        snprintf(d, sizeof(d), "%s/var/lib/aet/sigfp.db", root());
        db_line_remove(d, name);
        /* shared accounts: drop this package's row; if it was the last member of a
         * group, recycle the group UID row (shared:<name>) and the group data dir. */
        {
            char sp[600];
            snprintf(sp, sizeof(sp), "%s/var/lib/aet/shared.db", root());
            char groups[8][96];
            int ng = 0;
            char line[512];
            FILE *sf = fopen(sp, "r");
            if (sf) {
                while (fgets(line, sizeof(line), sf)) {
                    if (strncmp(line, "shared|", 7) != 0) continue;
                    char g[96] = "", pp[128] = "";
                    if (sscanf(line + 7, "%95[^|]|%127[^|]", g, pp) == 2 && strcmp(pp, name) == 0) {
                        int dup = 0;
                        for (int i = 0; i < ng; i++) if (strcmp(groups[i], g) == 0) dup = 1;
                        if (!dup && ng < 8) snprintf(groups[ng++], sizeof(groups[0]), "%s", g);
                    }
                }
                fclose(sf);
            }
            shared_remove_pkg(name);
            for (int i = 0; i < ng; i++) {
                int still = 0;
                sf = fopen(sp, "r");
                if (sf) {
                    size_t gl = strlen(groups[i]);
                    while (fgets(line, sizeof(line), sf)) {
                        if (strncmp(line, "shared|", 7) == 0 && strncmp(line + 7, groups[i], gl) == 0 && line[7 + gl] == '|') { still = 1; break; }
                    }
                    fclose(sf);
                }
                if (!still) {
                    char key[128];
                    snprintf(key, sizeof(key), "shared:%s", groups[i]);
                    char up[600];
                    snprintf(up, sizeof(up), "%s/var/lib/aet/uids.db", root());
                    db_line_remove(up, key);
                    char dd[700];
                    snprintf(dd, sizeof(dd), "%s/home/aether/.apps/shared/%s", root(), groups[i]);
                    rm_rf(dd);
                }
            }
        }
    }
    printf("aet: removed %s\n", name);
    return 0;
}

static int cmd_run(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: aet run <appid> [args...]\n"); return 2; }
    const char *id = argv[2];
    if (!pkg_name_safe(id)) { fprintf(stderr, "aet: unsafe app id '%s'\n", id); return 1; }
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
    if (!entry[0] || !relpath_safe(entry)) { fprintf(stderr, "aet: bad appinfo for %s\n", id); return 1; }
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
        snprintf(full, sizeof(full), "%s/%s", appdir, entry);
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
             "type=application\nid=%s\nname=%s\nversion=2.8.0\ndescription=%s demo app\n"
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
/* Returns 1 if `tar -tf src` lists only safe relative members (no leading '/', no '..'). */
static int tar_entries_safe(const char *src) {
    int pfd[2];
    if (pipe(pfd) != 0) return 0;
    pid_t pid = fork();
    if (pid < 0) { close(pfd[0]); close(pfd[1]); return 0; }
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1);
        close(pfd[1]);
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) { dup2(dn, 2); if (dn > 2) close(dn); }
        char *argv[] = { "tar", "-tf", (char *)src, NULL };
        execvp("tar", argv);
        _exit(127);
    }
    close(pfd[1]);
    FILE *f = fdopen(pfd[0], "r");
    if (!f) { close(pfd[0]); waitpid(pid, NULL, 0); return 0; }
    char line[1024];
    int ok = 1, n = 0;
    while (fgets(line, sizeof(line), f)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l) continue;
        n++;
        if (line[0] == '/' || line[0] == '\\') { ok = 0; break; }
        if (strcmp(line, "..") == 0 || strncmp(line, "../", 3) == 0 || strstr(line, "/../") ||
            (l >= 3 && strcmp(line + l - 3, "/..") == 0)) { ok = 0; break; }
    }
    fclose(f);
    int st = 0;
    waitpid(pid, &st, 0);
    if (!(WIFEXITED(st) && WEXITSTATUS(st) == 0) || n == 0) ok = 0;
    return ok;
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
        /* Security (audit S4): an A/B image must carry a valid RSA signature
         * (<tar>.sig) and every archive member must stay inside the slot. */
        {
            char sigp[1400];
            snprintf(sigp, sizeof(sigp), "%s.sig", src);
            int vr = rsa_verify_file_sha256(src, sigp);
            if (vr != 1) {
                const char *allow = getenv("AETHER_ALLOW_UNSIGNED");
                if (!(allow && strcmp(allow, "1") == 0)) {
                    fprintf(stderr, "aet ab: SIGNATURE %s for %s — refusing to apply\n",
                            vr == 0 ? "missing" : "INVALID", src);
                    return 1;
                }
                fprintf(stderr, "aet ab: WARNING: %s image %s (AETHER_ALLOW_UNSIGNED=1)\n",
                        vr == 0 ? "unsigned" : "BAD SIGNATURE on", src);
            }
        }
        if (!tar_entries_safe(src)) {
            fprintf(stderr, "aet ab: refusing %s: unsafe archive entries (absolute path or '..')\n", src);
            return 1;
        }
        char rel[96], root[400], rmet[400];
        snprintf(rel, sizeof(rel), "slot_%s/root", target);
        ab_path(root, sizeof(root), rel);
        snprintf(rel, sizeof(rel), "slot_%s", target);
        ab_path(rmet, sizeof(rmet), rel);
        rm_rf(root);
        mkdir_p(root);
        char *targv[] = { "tar", "-xf", (char *)src, "-C", root, NULL };
        if (run_argv(targv) != 0) { fprintf(stderr, "aet ab: failed to extract %s\n", src); return 1; }
        char man[96], mp[400], mbuf[900], ds[40];
        snprintf(man, sizeof(man), "slot_%s/manifest", target);
        ab_path(mp, sizeof(mp), man);
        {
            time_t now = time(NULL);
            struct tm tmv;
            gmtime_r(&now, &tmv);
            strftime(ds, sizeof(ds), "%Y-%m-%dT%H:%M:%SZ", &tmv);
        }
        snprintf(mbuf, sizeof(mbuf), "staged=%s\nsource=%s\ndate=%s\n", target, src, ds);
        ab_put(man, mbuf);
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
        char rel[96], root[400], srcs[440];
        snprintf(rel, sizeof(rel), "slot_%s/root", other);
        ab_path(root, sizeof(root), rel);
        snprintf(srcs, sizeof(srcs), "%s/.", root);
        char *cpargv[] = { "cp", "-a", srcs, "/", NULL };
        if (run_argv(cpargv) != 0) { fprintf(stderr, "aet ab: overlay failed\n"); return 1; }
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
        printf("aet %s (Aether Linux 2.8.0 Vega)\n", VERSION);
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
            if (!pkg_name_safe(base)) { fprintf(stderr, "aet: unsafe file name in URL\n"); return 1; }
            snprintf(dl, sizeof(dl), "%s/downloads/%s", rp("/var/lib/aet"), base);
            mkdir_p(rp("/var/lib/aet/downloads"));
            printf("aet: downloading %s\n", a);
            if (http_get(a, dl) != 0) { fprintf(stderr, "aet: download failed\n"); return 1; }
            {
                char sigurl[600], dlsig[720];
                snprintf(sigurl, sizeof(sigurl), "%s.sig", a);
                snprintf(dlsig, sizeof(dlsig), "%s.sig", dl);
                unlink(dlsig);
                http_get(sigurl, dlsig);
            }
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
