/* aot — AetherRT AOT translator (abc -> C -> native ELF .oat), ART's dex2oat analogue
 * usage: aot <in.abc> -o <out.oat> [--emit-c] [--keep-c]
 */
#include "abc.h"
#include "aetrt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>

static const unsigned char native_argc[38] = {
    1, 1, 1, 1, 2, 2, 0, 1, 0, 0,
    1, 1, 2, 0, 1, 1, 1, 3, 3, 1,
    6, 5, 1, 1, 1, 1, 1, 1, 6, 1,
    6, 4, 1, 1,
    6, 6, 7, 4
};

static int32_t rd_i32(const uint8_t *c) {
    return (int32_t)((uint32_t)c[0] | ((uint32_t)c[1] << 8) | ((uint32_t)c[2] << 16) | ((uint32_t)c[3] << 24));
}
static uint32_t rd_u32(const uint8_t *c) { return (uint32_t)rd_i32(c); }
static uint16_t rd_u16(const uint8_t *c) { return (uint16_t)(c[0] | (c[1] << 8)); }

static void emit_cstr(FILE *o, const char *s) {
    fputc('"', o);
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        if (*p == '\\') fputs("\\\\", o);
        else if (*p == '"') fputs("\\\"", o);
        else if (*p == '\n') fputs("\\n", o);
        else if (*p == '\t') fputs("\\t", o);
        else if (*p >= 32 && *p < 127) fputc(*p, o);
        else fprintf(o, "\\%03o", *p);
    }
    fputc('"', o);
}

static int gen_func(FILE *o, AbcProgram *p, uint32_t fi) {
    AbcFunc *fn = &p->funcs[fi];
    const uint8_t *c = fn->code;
    uint32_t n = fn->code_len, pc = 0;
    int nl = fn->nlocals > fn->nparams ? fn->nlocals : fn->nparams;
    if (nl < 1) nl = 1;
    fprintf(o, "static i64 fn_%u(const i64 *p) {\n", fi);
    fprintf(o, "  i64 lv[%d]; i64 st[512]; int sp = 0; (void)p; (void)lv; (void)st; (void)sp;\n", nl);
    for (int i = 0; i < fn->nparams; i++) fprintf(o, "  lv[%d] = p[%d];\n", i, i);
    fprintf(o, "L%u_0: ;\n", fi);
    while (pc < n) {
        uint32_t at = pc;
        uint8_t op = c[pc++];
        switch (op) {
        case OP_NOP: fprintf(o, "  ;\n"); break;
        case OP_PUSH:
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated push\n"); return -1; }
            fprintf(o, "  st[sp++] = %lldLL;\n", (long long)rd_i32(c + pc)); pc += 4; break;
        case OP_PUSHS: {
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated pushs\n"); return -1; }
            uint32_t idx = rd_u32(c + pc); pc += 4;
            if (idx >= p->nconst) { fprintf(stderr, "aot: bad const idx\n"); return -1; }
            fprintf(o, "  st[sp++] = (i64)(long)K[%u];\n", idx); break;
        }
        case OP_LOAD:
            if (pc + 2 > n) { fprintf(stderr, "aot: truncated load\n"); return -1; }
            fprintf(o, "  st[sp++] = lv[%u];\n", rd_u16(c + pc)); pc += 2; break;
        case OP_STORE:
            if (pc + 2 > n) { fprintf(stderr, "aot: truncated store\n"); return -1; }
            fprintf(o, "  lv[%u] = st[--sp];\n", rd_u16(c + pc)); pc += 2; break;
        case OP_GLOAD:
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated gload\n"); return -1; }
            fprintf(o, "  st[sp++] = G[%u];\n", rd_u32(c + pc)); pc += 4; break;
        case OP_GSTORE:
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated gstore\n"); return -1; }
            fprintf(o, "  G[%u] = st[--sp];\n", rd_u32(c + pc)); pc += 4; break;
        case OP_POP: fprintf(o, "  sp--;\n"); break;
        case OP_DUP: fprintf(o, "  st[sp] = st[sp-1]; sp++;\n"); break;
        case OP_ADD: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = (i64)((u64)st[sp-1] + (u64)b); }\n"); break;
        case OP_SUB: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = (i64)((u64)st[sp-1] - (u64)b); }\n"); break;
        case OP_MUL: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = (i64)((u64)st[sp-1] * (u64)b); }\n"); break;
        case OP_DIV: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = b ? st[sp-1] / b : 0; }\n"); break;
        case OP_MOD: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = b ? st[sp-1] %% b : 0; }\n"); break;
        case OP_NEG: fprintf(o, "  st[sp-1] = (i64)(-(u64)st[sp-1]);\n"); break;
        case OP_BAND: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] &= b; }\n"); break;
        case OP_BOR: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] |= b; }\n"); break;
        case OP_BNOT: fprintf(o, "  st[sp-1] = ~st[sp-1];\n"); break;
        case OP_BXOR: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] ^= b; }\n"); break;
        case OP_SHL: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = (i64)((u64)st[sp-1] << ((u64)b & 63)); }\n"); break;
        case OP_SHR: fprintf(o, "  { i64 b = st[--sp]; st[sp-1] >>= ((u64)b & 63); }\n"); break;
        case OP_EQ: case OP_NE: case OP_LT: case OP_LE: case OP_GT: case OP_GE: {
            const char *sym = op == OP_EQ ? "==" : op == OP_NE ? "!=" : op == OP_LT ? "<" : op == OP_LE ? "<=" : op == OP_GT ? ">" : ">=";
            fprintf(o, "  { i64 b = st[--sp]; st[sp-1] = (st[sp-1] %s b) ? 1 : 0; }\n", sym); break;
        }
        case OP_LNOT: fprintf(o, "  st[sp-1] = !st[sp-1];\n"); break;
        case OP_JMP: case OP_JZ: case OP_JNZ: {
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated jump\n"); return -1; }
            int32_t rel = rd_i32(c + pc); pc += 4;
            int64_t tgt = (int64_t)pc + rel;
            if (tgt < 0 || tgt > (int64_t)n) { fprintf(stderr, "aot: jump target out of range\n"); return -1; }
            if (op == OP_JMP) fprintf(o, "  goto L%u_%lld;\n", fi, (long long)tgt);
            else if (op == OP_JZ) fprintf(o, "  if (!st[--sp]) goto L%u_%lld;\n", fi, (long long)tgt);
            else fprintf(o, "  if (st[--sp]) goto L%u_%lld;\n", fi, (long long)tgt);
            break;
        }
        case OP_CALL: {
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated call\n"); return -1; }
            uint32_t tf = rd_u32(c + pc); pc += 4;
            if (tf >= p->nfunc) { fprintf(stderr, "aot: bad call target\n"); return -1; }
            int ac = p->funcs[tf].nparams;
            fprintf(o, "  { i64 _r = fn_%u(&st[sp - %d]); sp -= %d; st[sp++] = _r; }\n", tf, ac, ac);
            break;
        }
        case OP_CALLN: {
            if (pc + 4 > n) { fprintf(stderr, "aot: truncated calln\n"); return -1; }
            uint32_t ni = rd_u32(c + pc); pc += 4;
            if (ni >= 38) { fprintf(stderr, "aot: bad native index\n"); return -1; }
            int ac = native_argc[ni];
            fprintf(o, "  { i64 _r = aetrt_native(%u, &st[sp - %d], %d); sp -= %d; st[sp++] = _r; }\n", ni, ac, ac, ac);
            break;
        }
        case OP_RET: fprintf(o, "  return sp > 0 ? st[--sp] : 0;\n"); break;
        case OP_NEWARR: fprintf(o, "  st[sp-1] = (i64)(long)rt_newarr(st[sp-1]);\n"); break;
        case OP_ALOAD: fprintf(o, "  { i64 idx = st[--sp], arr = st[--sp]; st[sp++] = rt_arr_get((const i64 *)(long)arr, idx); }\n"); break;
        case OP_ASTORE: fprintf(o, "  { i64 v = st[--sp], idx = st[--sp], arr = st[--sp]; rt_arr_set((i64 *)(long)arr, idx, v); }\n"); break;
        case OP_ALEN: fprintf(o, "  { i64 arr = st[--sp]; st[sp++] = rt_arr_len((const i64 *)(long)arr); }\n"); break;
        case OP_HALT: fprintf(o, "  return 0;\n"); break;
        default:
            fprintf(stderr, "aot: illegal opcode 0x%02x at %u in %s\n", op, at, fn->name);
            return -1;
        }
        fprintf(o, "L%u_%u: ;\n", fi, pc);
    }
    fprintf(o, "  return 0;\n}\n\n");
    return 0;
}

static int find_in_path(const char *name, char *out, size_t outsz) {
    out[0] = 0;
    if (strchr(name, '/')) {
        if (access(name, X_OK) == 0) { snprintf(out, outsz, "%s", name); return 1; }
        return 0;
    }
    const char *path = getenv("PATH");
    if (!path) path = "/usr/bin:/bin:/usr/local/bin";
    char buf[1024], cand[1200];
    snprintf(buf, sizeof(buf), "%s", path);
    char *save = NULL;
    for (char *dir = strtok_r(buf, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
        snprintf(cand, sizeof(cand), "%s/%s", dir, name);
        if (access(cand, X_OK) == 0) { snprintf(out, outsz, "%s", cand); return 1; }
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *in = NULL, *ou = NULL;
    int emit_c = 0, keep_c = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) ou = argv[++i];
        else if (strcmp(argv[i], "--emit-c") == 0) emit_c = 1;
        else if (strcmp(argv[i], "--keep-c") == 0) keep_c = 1;
        else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("usage: aot <in.abc> -o <out.oat> [--emit-c] [--keep-c]\n");
            return 0;
        } else in = argv[i];
    }
    if (!in || !ou) {
        fprintf(stderr, "usage: aot <in.abc> -o <out.oat> [--emit-c] [--keep-c]\n");
        return 2;
    }
    AbcProgram p;
    if (abc_load(in, &p) < 0) return 1;

    char cpath[256];
    if (emit_c) snprintf(cpath, sizeof(cpath), "%s", ou);
    else snprintf(cpath, sizeof(cpath), "/tmp/aot_%d.c", (int)getpid());
    FILE *o = fopen(cpath, "w");
    if (!o) { fprintf(stderr, "aot: cannot write %s\n", cpath); return 1; }
    fprintf(o, "/* generated by aether aot from %s */\n", in);
    fprintf(o, "typedef long i64; typedef unsigned long u64;\n");
    fprintf(o, "extern void aetrt_init(int argc, char **argv);\n");
    fprintf(o, "extern i64 aetrt_native(int idx, const i64 *args, int argc);\n");
    fprintf(o, "extern i64 *rt_newarr(i64 n); extern i64 rt_arr_get(const i64 *a, i64 i);\n");
    fprintf(o, "extern void rt_arr_set(i64 *a, i64 i, i64 v); extern i64 rt_arr_len(const i64 *a);\n");
    fprintf(o, "static const char *K[%u] = {", p.nconst ? p.nconst : 1);
    for (uint32_t i = 0; i < p.nconst; i++) { if (i) fputc(',', o); emit_cstr(o, p.consts[i]); }
    if (!p.nconst) fputc('"', o), fputc('"', o);
    fprintf(o, "};\n");
    fprintf(o, "static i64 G[%u];\n", p.nglob ? p.nglob : 1);
    for (uint32_t f = 0; f < p.nfunc; f++) fprintf(o, "static i64 fn_%u(const i64 *p);\n", f);
    for (uint32_t f = 0; f < p.nfunc; f++) {
        if (gen_func(o, &p, f) < 0) { fclose(o); if (!emit_c) unlink(cpath); return 1; }
    }
    fprintf(o, "int main(int argc, char **argv) {\n  static i64 dummy[1];\n  aetrt_init(argc, argv);\n  i64 r = fn_%u(dummy);\n  (void)K; (void)G;\n  return (int)(r & 0xff);\n}\n", p.entry);
    fclose(o);
    if (emit_c) { printf("aot: emitted C to %s\n", ou); return 0; }

    /* locate runtime dir */
    const char *rt = getenv("AETRT_DIR");
    if (!rt || !*rt) rt = "/usr/share/aether/rt";
    char rt_c[512], rt_agp[512], rt_hdr[512];
    snprintf(rt_c, sizeof(rt_c), "%s/aetrt.c", rt);
    snprintf(rt_agp, sizeof(rt_agp), "%s/agp_rt.c", rt);
    snprintf(rt_hdr, sizeof(rt_hdr), "%s/aetrt.h", rt);
    if (access(rt_c, R_OK) != 0 || access(rt_agp, R_OK) != 0 || access(rt_hdr, R_OK) != 0) {
        fprintf(stderr, "aot: runtime sources not found in %s (set AETRT_DIR)\n", rt);
        unlink(cpath);
        return 1;
    }
    /* find a C compiler */
    char cc[512] = "";
    int is_tcc = 0;
    const char *envcc = getenv("AOT_CC");
    if (envcc && *envcc) {
        if (find_in_path(envcc, cc, sizeof(cc))) is_tcc = (strstr(cc, "tcc") != NULL);
    }
    if (!*cc) {
        if (find_in_path("tcc", cc, sizeof(cc))) is_tcc = 1;
    }
    if (!*cc) {
        if (find_in_path("gcc", cc, sizeof(cc))) is_tcc = 0;
        else if (find_in_path("cc", cc, sizeof(cc))) is_tcc = 0;
    }
    if (!*cc) {
        fprintf(stderr, "aot: no C compiler found (looked for tcc/gcc/cc)\n");
        unlink(cpath);
        return 1;
    }
    char *args[12];
    int ai = 0;
    args[ai++] = cc;
    if (!is_tcc) { args[ai++] = "-O1"; args[ai++] = "-fwrapv"; args[ai++] = "-w"; }
    args[ai++] = "-o"; args[ai++] = (char *)ou;
    args[ai++] = cpath;
    args[ai++] = rt_c;
    args[ai++] = rt_agp;
    args[ai] = NULL;
    pid_t pid = fork();
    if (pid == 0) {
        execvp(cc, args);
        _exit(127);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    if (!keep_c) unlink(cpath);
    if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) {
        fprintf(stderr, "aot: compilation failed (compiler: %s)\n", cc);
        return 1;
    }
    chmod(ou, 0755);
    printf("aot: %s -> %s (%s)\n", in, ou, cc);
    return 0;
}
