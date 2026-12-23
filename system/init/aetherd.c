/* aetherd — Aether Linux init (PID 1)
 * mounts pseudo-filesystems, sets up devices, supervises services,
 * starts the runlevel (desktop AURORA or root shell), serves /run/aetherd.sock
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <sys/reboot.h>
#include <sys/poll.h>
#include <sys/ioctl.h>
#include <sys/xattr.h>
#include <termios.h>
#include <time.h>
#include <sys/file.h>
#include <dirent.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <linux/seccomp.h>
#include <linux/filter.h>
#include <linux/audit.h>
#include <linux/capability.h>

#include "../aet/sha256.h"

#define AETHERD_SOCK "/run/aetherd.sock"
#define AETHER_LOGIN_UID_FILE "/run/aether-login.uid"
#define AETHERD_VERSION "2.8.0"
#define MAX_SERVICES 32
#define MAX_ARGS 16

typedef struct {
    char name[32];
    char cmd[256];
    pid_t pid;
    int restarts;
    time_t last_start;
    int autostart;
} Service;

static Service svcs[MAX_SERVICES];
static int nsvc = 0;
static int listen_fd = -1;
static char g_runlevel[32] = "desktop";
static pid_t g_desktop_pid = 0;
static pid_t g_shell_pid = 0;
static volatile sig_atomic_t g_sigchld = 0;
static volatile sig_atomic_t g_stop = 0;

static void logmsg(const char *fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 1) n = (int)sizeof(buf) - 1; /* vsnprintf returns the untruncated length */
    if (n > 0) {
        int fd = open("/dev/console", O_WRONLY | O_NOCTTY);
        if (fd < 0) fd = 2;
        if (fd >= 0) {
            ssize_t r = write(fd, buf, (size_t)n);
            (void)r;
            ssize_t r2 = write(fd, "\n", 1);
            (void)r2;
            if (fd > 2) close(fd);
        }
        int lf = open("/var/log/aether.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lf >= 0) {
            ssize_t r = write(lf, buf, (size_t)n);
            (void)r;
            ssize_t r2 = write(lf, "\n", 1);
            (void)r2;
            close(lf);
        }
    }
}

static void on_chld(int sig) { (void)sig; g_sigchld = 1; }
static void on_term(int sig) { (void)sig; g_stop = 1; }

static int mkdir_p(const char *path, mode_t mode) {
    char tmp[256];
    snprintf(tmp, sizeof(tmp), "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') { *p = 0; mkdir(tmp, mode); *p = '/'; }
    }
    return mkdir(tmp, mode);
}

static void do_mount(const char *src, const char *tgt, const char *fstype, unsigned long flags) {
    mkdir_p(tgt, 0755);
    if (mount(src, tgt, fstype, flags, NULL) < 0) {
        /* not fatal: devtmpfs may be absent on some configs */
        if (strcmp(fstype, "proc") == 0 || strcmp(fstype, "sysfs") == 0)
            logmsg("aetherd: mount %s on %s failed: %s", fstype, tgt, strerror(errno));
    }
}

static int path_exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

/* Persistent storage: if a block disk (/dev/vda, /dev/sda, ...) is attached, format it
 * on first use (ext2 via busybox mkfs.ext2) and bind-mount stateful directories onto it. */
static void bind_persist(const char *target) {
    char src[256];
    snprintf(src, sizeof(src), "/data%s", target);
    mkdir_p(src, 0755);
    mkdir_p(target, 0755);
    if (mount(src, target, NULL, MS_BIND, NULL) < 0)
        logmsg("aetherd: bind %s -> %s failed: %s", src, target, strerror(errno));
    else
        logmsg("aetherd: persist bind %s", target);
}

static void run_sh(const char *cmd) {
    pid_t pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_WRONLY);
        if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); if (dn > 2) close(dn); }
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(0);
    }
    int st = 0;
    waitpid(pid, &st, 0);
}
static int dir_has_entries(const char *path) {
    DIR *d = opendir(path);
    if (!d) return 0;
    struct dirent *de;
    int n = 0;
    while ((de = readdir(d))) if (strcmp(de->d_name, ".") && strcmp(de->d_name, "..")) { n = 1; break; }
    closedir(d);
    return n;
}

static void setup_persist(void) {
    static const char *cands[] = { "/dev/vda", "/dev/sda", "/dev/vdb", "/dev/sdb", "/dev/nvme0n1", NULL };
    const char *dev = NULL;
    for (int i = 0; cands[i]; i++) if (path_exists(cands[i])) { dev = cands[i]; break; }
    if (!dev) {
        logmsg("aetherd: no persistent disk found, running live (changes are lost on reboot)");
        return;
    }
    mkdir_p("/data", 0755);
    int fresh = 0;
    if (mount(dev, "/data", "ext4", 0, NULL) != 0) {
        /* format as ext2 (mountable by ext4 driver) on first use */
        pid_t pid = fork();
        if (pid == 0) {
            int dn = open("/dev/null", O_WRONLY);
            if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); }
            execl("/sbin/mkfs.ext2", "mkfs.ext2", "-F", dev, (char *)NULL);
            execl("/bin/mkfs.ext2", "mkfs.ext2", "-F", dev, (char *)NULL);
            _exit(127);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        fresh = 1;
        if (mount(dev, "/data", "ext4", 0, NULL) != 0) {
            logmsg("aetherd: WARNING: cannot mount persistent disk %s: %s (running live)", dev, strerror(errno));
            return;
        }
    } else {
        fresh = !path_exists("/data/.aether_persist");
    }
    mkdir_p("/data/var/lib/aet", 0755);
    mkdir_p("/data/var/cache/aet", 0755);
    mkdir_p("/data/home/aether", 0755);
    mkdir_p("/data/etc/aether", 0755);
    mkdir_p("/data/usr/share/applications", 0755);
    mkdir_p("/data/usr/share/aether/apps", 0755);
    mkdir_p("/data/opt", 0755);
    mkdir_p("/data/aether_modules", 0755);
    if (fresh) {
        run_sh("cp -a /etc/aether/. /data/etc/aether/ 2>/dev/null");
        int f = open("/data/.aether_persist", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (f >= 0) { ssize_t r = write(f, "aether-persist-v1\n", 18); (void)r; close(f); }
    }
    /* seed the persisted app directories from the image the first time they are empty
     * (also upgrades existing 0.2-0.4 disks) so preinstalled apps stay visible */
    if (!dir_has_entries("/data/usr/share/applications"))
        run_sh("cp -a /usr/share/applications/. /data/usr/share/applications/ 2>/dev/null");
    if (!dir_has_entries("/data/usr/share/aether/apps"))
        run_sh("cp -a /usr/share/aether/apps/. /data/usr/share/aether/apps/ 2>/dev/null");
    /* 2.0: whole-root overlay persistence. /data/ovl/lower keeps a copy of the image
     * directories as the read-only lower layer, /data/ovl/upper receives every change,
     * /data/ovl/work is scratch. If the kernel refuses overlayfs we fall back to the
     * per-directory bind mounts used since 0.2. */
    static const char *ovldirs[] = { "etc", "usr", "opt", "root", "home", "var", NULL };
    run_sh("mkdir -p /data/ovl/lower /data/ovl/upper /data/ovl/work");
    int ovl_mounted = 0, ovl_ok = 1;
    for (int i = 0; ovldirs[i]; i++) {
        char low[128], up[128], wk[128], mnt[128], opt[420], cp[320];
        snprintf(low, sizeof(low), "/data/ovl/lower/%s", ovldirs[i]);
        snprintf(up, sizeof(up), "/data/ovl/upper/%s", ovldirs[i]);
        snprintf(wk, sizeof(wk), "/data/ovl/work/%s", ovldirs[i]);
        snprintf(mnt, sizeof(mnt), "/%s", ovldirs[i]);
        mkdir_p(low, 0755); mkdir_p(up, 0755); mkdir_p(wk, 0755);
        if (!dir_has_entries(low)) {
            snprintf(cp, sizeof(cp), "cp -a /%s/. %s/ 2>/dev/null", ovldirs[i], low);
            run_sh(cp);
        }
        snprintf(opt, sizeof(opt), "lowerdir=%s,upperdir=%s,workdir=%s", low, up, wk);
        if (mount("overlay", mnt, "overlay", 0, opt) != 0) {
            logmsg("aetherd: overlay mount on /%s failed: %s", ovldirs[i], strerror(errno));
            ovl_ok = 0;
            break;
        }
        ovl_mounted++;
    }
    if (ovl_ok) {
        mkdir_p("/home/aether", 0755);
        logmsg("aetherd: persistent storage on %s mounted at /data (%s), overlay persistence ACTIVE (%d dirs)", dev, fresh ? "fresh" : "existing", ovl_mounted);
        sync();
        return;
    }
    for (int i = ovl_mounted - 1; i >= 0; i--) {
        char mnt[32];
        snprintf(mnt, sizeof(mnt), "/%s", ovldirs[i]);
        umount(mnt);
    }
    bind_persist("/etc/aether");
    bind_persist("/var/lib/aet");
    bind_persist("/var/cache/aet");
    bind_persist("/home");
    bind_persist("/usr/share/applications");
    bind_persist("/usr/share/aether/apps");
    bind_persist("/opt");
    logmsg("aetherd: persistent storage on %s mounted at /data (%s), bind mode", dev, fresh ? "fresh" : "existing");
    sync();
}

static void trim(char *s);
static int boot_has(const char *kv);
static void selinux_label_files(void);
static int selinux_setcurrent(const char *type);
/* SELinux: if a compiled policy is installed (/etc/selinux/policy), load it into the
 * kernel LSM (/sys/fs/selinux/load). Enforcing is the default since 2.8.0; boot with
 * selinux=permissive to relax, selinux=0 to skip loading entirely. */
static void selinux_init(void) {
    if (access("/sys/fs/selinux", F_OK) != 0 || access("/sys/fs/selinux/load", F_OK) != 0) {
        if (mkdir("/sys/fs/selinux", 0755) != 0 && errno != EEXIST)
            logmsg("selinux: mkdir /sys/fs/selinux failed: %s", strerror(errno));
        if (mount("selinuxfs", "/sys/fs/selinux", "selinuxfs", 0, NULL) != 0 && errno != EBUSY) {
            logmsg("selinux: LSM inactive in this kernel (mount selinuxfs: %s)", strerror(errno));
            return;
        }
    }
    if (boot_has("selinux=0")) { logmsg("selinux: disabled by boot parameter"); return; }
    const char *pol = "/etc/selinux/policy";
    int pf = open(pol, O_RDONLY);
    if (pf < 0) { logmsg("selinux: no policy at %s, staying disabled", pol); return; }
    int lf = open("/sys/fs/selinux/load", O_WRONLY);
    if (lf < 0) {
        int e = errno;
        close(pf);
        logmsg("selinux: cannot open /sys/fs/selinux/load (%s), dir=%d, load=%d", strerror(e),
               access("/sys/fs/selinux", F_OK), access("/sys/fs/selinux/load", F_OK));
        return;
    }
    /* selinuxfs "load" expects the complete binary policy in ONE write()
     * call: it parses the buffer of a single write. Streaming it in 64 KiB
     * chunks makes the kernel try to parse a truncated policy (EINVAL). */
    size_t cap = 256 * 1024, tot = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) { close(pf); close(lf); logmsg("selinux: out of memory"); return; }
    for (;;) {
        if (tot == cap) {
            if (cap >= 16 * 1024 * 1024) break;
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) break;
            buf = nb;
        }
        ssize_t n = read(pf, buf + tot, cap - tot);
        if (n < 0) { if (errno == EINTR) continue; break; }
        if (n == 0) break;
        tot += (size_t)n;
    }
    close(pf);
    ssize_t w = write(lf, buf, tot);
    int failed = (w != (ssize_t)tot) ? (w < 0 ? errno : EIO) : 0;
    close(lf);
    free(buf);
    if (failed) { logmsg("selinux: policy load failed (%zu bytes): %s", tot, strerror(failed)); return; }
    /* PID 1 exec'd before the policy existed, so the kernel left it in kernel_t.
     * Switch ourselves into the init_t domain now (permissive still: the enforce
     * knob has not been flipped yet) so aetherd runs with its intended rules and
     * every child inherits init_t before selinux_setexeccon() picks a domain. */
    if (selinux_setcurrent("init_t") != 0)
        logmsg("selinux: could not enter init_t: %s", strerror(errno));
    /* Enforcing is the default since 2.8.0; boot with selinux=permissive to relax,
     * selinux=0 to disable entirely (handled above). */
    int enforce = boot_has("selinux=permissive") ? 0 : 1;
    int ef = open("/sys/fs/selinux/enforce", O_WRONLY);
    if (ef >= 0) { const char *v = enforce ? "1" : "0"; ssize_t r = write(ef, v, 1); (void)r; close(ef); }
    logmsg("selinux: policy loaded (%zu bytes), mode=%s", tot, enforce ? "enforcing" : "permissive");
    /* the policy is live now: give the key executables their own labels (aetherd
     * plays setfiles/restorecon here, see rootfs/etc/selinux/file_contexts).
     * Runs after setup_persist() but BEFORE setup_system_ro(), so the initramfs
     * /system and /bin files are still writable when the xattrs are set.  A
     * persistent /system volume mounted read-only later keeps unlabeled_t
     * (needs build-time labelling with setfiles). */
    selinux_label_files();
}

/* ---------------- SELinux file labelling ----------------
 * Without a label every rootfs inode is unlabeled_t, so the per-domain file rules
 * of the policy are inert.  aetherd therefore applies the same (path -> type) table
 * as rootfs/etc/selinux/file_contexts (both generated by tools/gen_selinux_policy.py)
 * with setxattr("security.selinux").  The value is the full context
 * "system_u:object_r:<type>" - the kernel's inode-context parser rejects a bare
 * type name, and a non-MLS policy (ours) also rejects an MLS ":s0" suffix with
 * -EINVAL, so no MLS field is written - NUL terminated with the NUL counted in
 * the length, like libselinux's setfilecon().  Best effort only: /system is mounted read-only, overlayfs may
 * refuse the security.* namespace, files may be absent -> we log the first few
 * failures and never fail the boot (permissive and enforcing behave the same). */
static const char *const g_label_init[] = {
    "/sbin/aetherd", "/system/init/aetherd", "/usr/bin/aetherd", NULL
};
static const char *const g_label_shell[] = {
    "/bin/sh", "/bin/busybox", "/bin/toybox", "/usr/bin/sh", "/usr/bin/busybox",
    "/system/aurora/aurora-term", "/system/aurora/aurora-files",
    "/system/bin/aurora-term", "/system/bin/aurora-files",
    "/usr/bin/aurora-term", "/usr/bin/aurora-files", NULL
};
static const char *const g_label_desktop[] = {
    "/system/aurora/aurora-desktop", "/system/aurora/aurora-settings", "/system/aurora/aurora-browser",
    "/usr/bin/aurora-desktop", "/usr/bin/aurora-settings", "/usr/bin/aurora-browser",
    /* built-in Aurora components (see APPS in system/Makefile): /system/bin + /usr/bin symlinks */
    "/system/bin/aurora-desktop", "/system/bin/aurora-settings", "/system/bin/aurora-browser",
    "/system/bin/aurora-store", "/system/bin/aurora-edit", "/system/bin/aurora-calc",
    "/system/bin/aurora-about", "/system/bin/aurora-audio", "/system/bin/aurora-login",
    "/system/bin/aurora-logs", "/system/bin/aurora-bl", "/system/bin/aurora-root",
    "/system/bin/aurora-installer", "/system/bin/aurora-sysinstall",
    "/usr/bin/aurora-store", "/usr/bin/aurora-edit", "/usr/bin/aurora-calc",
    "/usr/bin/aurora-about", "/usr/bin/aurora-audio", "/usr/bin/aurora-login",
    "/usr/bin/aurora-logs", "/usr/bin/aurora-bl", "/usr/bin/aurora-root",
    "/usr/bin/aurora-installer", "/usr/bin/aurora-sysinstall", NULL
};
static const char *const g_label_app[] = {
    "/usr/share/aether/apps",   /* real install dir used by aet (system/aet/aet.c) */
    "/system/apps", "/usr/apps", "/opt", NULL
};

static void selinux_label_group(const char *const *paths, const char *type,
                                int *ok, int *seen, int *shown) {
    char ctx[128];
    int n = snprintf(ctx, sizeof(ctx), "system_u:object_r:%s", type);
    if (n <= 0 || (size_t)n >= sizeof(ctx)) return;
    for (int i = 0; paths[i]; i++) {
        if (access(paths[i], F_OK) != 0) continue;   /* not present in this rootfs */
        (*seen)++;
        /* open() follows symlinks on purpose: the /usr/bin entries are symlinks to
         * /system/bin, so the file itself (not the link) gets the label. */
        int fd = open(paths[i], O_RDONLY | O_CLOEXEC);
        int r = fd < 0 ? -1 : fsetxattr(fd, "security.selinux", ctx, (size_t)n + 1, 0);
        int e = errno;
        if (fd >= 0) close(fd);
        if (r == 0) { (*ok)++; continue; }
        if (*shown < 4) {   /* cap the noise: one line per failing path, at most 4 paths */
            logmsg("selinux: cannot label %s as %s (%s)", paths[i], type, strerror(e));
            (*shown)++;
        }
    }
}

/* ---- recursive file_contexts labelling (aetherd plays setfiles) ---- */
#define SEL_MAX_RULES 64
static char g_sel_pat[SEL_MAX_RULES][96];
static char g_sel_type[SEL_MAX_RULES][24];
static int g_sel_nrules = -1;
static int g_sel_ok = 0, g_sel_seen = 0, g_sel_shown = 0;

static void selinux_load_rules(void) {
    if (g_sel_nrules >= 0) return;
    g_sel_nrules = 0;
    FILE *f = fopen("/etc/selinux/file_contexts", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f) && g_sel_nrules < SEL_MAX_RULES) {
        trim(line);
        if (!line[0] || line[0] == '#') continue;
        char *sp = line;
        while (*sp && *sp != ' ' && *sp != '\t') sp++;
        if (!*sp) continue;
        *sp++ = 0;
        while (*sp == ' ' || *sp == '\t') sp++;
        char *te = sp;
        while (*te && *te != ' ' && *te != '\t') te++;
        *te = 0;
        if (!sp[0]) continue;
        snprintf(g_sel_pat[g_sel_nrules], sizeof(g_sel_pat[0]), "%s", line);
        snprintf(g_sel_type[g_sel_nrules], sizeof(g_sel_type[0]), "%s", sp);
        g_sel_nrules++;
    }
    fclose(f);
}

/* glob-lite matcher covering the syntax used in file_contexts:
 * literal chars, ".*" (any run), "[^/]*" (any run of non-slash), "?" (one char),
 * and a trailing "(/.*)?" (the path itself or anything below it). */
static int sel_match_here(const char *p, const char *s) {
    while (*p) {
        if (p[0] == '.' && p[1] == '*') {
            p += 2;
            if (!*p) return 1;
            for (const char *q = s;; q++) {
                if (sel_match_here(p, q)) return 1;
                if (!*q) return 0;
            }
        }
        if (p[0] == '[' && p[1] == '^' && p[2] == '/' && p[3] == ']' && p[4] == '*') {
            p += 5;
            if (!*p) return 1;
            for (const char *q = s;; q++) {
                if (sel_match_here(p, q)) return 1;
                if (!*q || *q == '/') return 0;
            }
        }
        if (*p == '?') { p++; if (!*s) return 0; s++; continue; }
        if (*p != *s) return 0;
        p++; s++;
    }
    return *s == 0;
}
static int selinux_rule_match(const char *pat, const char *path) {
    size_t pl = strlen(pat);
    if (pl > 6 && strcmp(pat + pl - 6, "(/.*)?") == 0) {
        char base[96];
        if (pl - 6 >= sizeof(base)) return 0;
        memcpy(base, pat, pl - 6);
        base[pl - 6] = 0;
        if (sel_match_here(base, path)) return 1;
        size_t bl = strlen(base);
        return strncmp(path, base, bl) == 0 && path[bl] == '/';
    }
    return sel_match_here(pat, path);
}
static const char *selinux_ctx_for(const char *path) {
    const char *type = NULL;
    for (int i = 0; i < g_sel_nrules; i++)
        if (selinux_rule_match(g_sel_pat[i], path)) type = g_sel_type[i]; /* last match wins */
    return type;
}
static void selinux_label_one(const char *path, int is_link) {
    if (g_sel_seen > 8000) return;
    const char *type = selinux_ctx_for(path);
    if (!type) return;
    char ctx[128];
    int n = snprintf(ctx, sizeof(ctx), "system_u:object_r:%s", type);
    if (n <= 0 || (size_t)n >= sizeof(ctx)) return;
    g_sel_seen++;
    int r;
    if (is_link) r = lsetxattr(path, "security.selinux", ctx, (size_t)n + 1, 0);
    else {
        int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        r = fd < 0 ? -1 : fsetxattr(fd, "security.selinux", ctx, (size_t)n + 1, 0);
        int e = errno;
        if (fd >= 0) close(fd);
        if (r != 0) {
            if (g_sel_shown < 6) { logmsg("selinux: cannot label %s as %s (%s)", path, type, strerror(e)); g_sel_shown++; }
            return;
        }
    }
    if (r == 0) g_sel_ok++;
    else if (g_sel_shown < 6) { logmsg("selinux: cannot label %s as %s (%s)", path, type, strerror(errno)); g_sel_shown++; }
}
static void selinux_label_tree_walk(const char *dir, int depth) {
    if (depth > 10 || g_sel_seen > 8000) return;
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        char p[512];
        int n = snprintf(p, sizeof(p), "%s/%s", dir, de->d_name);
        if (n <= 0 || (size_t)n >= sizeof(p)) continue;
        struct stat st;
        if (lstat(p, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) { selinux_label_one(p, 1); continue; }
        selinux_label_one(p, 0);
        if (S_ISDIR(st.st_mode)) selinux_label_tree_walk(p, depth + 1);
    }
    closedir(d);
}
/* Recursively apply /etc/selinux/file_contexts to a directory tree.
 * Runs before /system is remounted read-only (and on an external /system
 * partition while it is still mounted rw). Returns number of labels applied. */
static int selinux_label_tree(const char *root) {
    selinux_load_rules();
    if (g_sel_nrules <= 0) return 0;
    int before = g_sel_ok;
    struct stat st;
    if (stat(root, &st) == 0 && S_ISDIR(st.st_mode)) selinux_label_tree_walk(root, 0);
    return g_sel_ok - before;
}

static void selinux_label_files(void) {
    int ok = 0, seen = 0, shown = 0;
    selinux_label_group(g_label_init, "init_t", &ok, &seen, &shown);
    selinux_label_group(g_label_shell, "shell_t", &ok, &seen, &shown);
    selinux_label_group(g_label_desktop, "desktop_t", &ok, &seen, &shown);
    selinux_label_group(g_label_app, "app_t", &ok, &seen, &shown);
    /* recursive pass over the whole /system tree using file_contexts */
    selinux_load_rules();
    if (g_sel_nrules > 0) selinux_label_tree_walk("/system", 0);
    logmsg("selinux: labelled %d/%d files (tree rules: %d, applied: %d)",
           ok + g_sel_ok, seen + g_sel_seen, g_sel_nrules, g_sel_ok);
}

/* ---------------- bootloader lock ----------------
 * Default LOCKED. The state file carries a checksum: official unlock via
 * aetherctl keeps all data; a tampered / third-party-modified state file is
 * treated as an illicit unlock -> user data is wiped and state resets to LOCKED. */
#define BL_PATH "/etc/aether/bootloader.conf"
/* 2.8.0: the state file carries a SHA-256 integrity digest ("aether-bl-v2|<state>")
 * instead of the 32-bit FNV-1a checksum used up to 2.7.0. v1 files are migrated
 * in place on first boot (accepted only if the legacy checksum matches). */
static void bl_sha(const char *state, char out[65]) {
    char buf[128];
    snprintf(buf, sizeof(buf), "aether-bl-v2|%s", state);
    sha256_hex(buf, strlen(buf), out);
}
static unsigned bl_checksum_v1(const char *state) {
    unsigned h = 2166136261u;
    const char *salt = "aether-bl-v1-golden-key";
    while (*salt) { h ^= (unsigned char)*salt++; h *= 16777619u; }
    while (*state) { h ^= (unsigned char)*state++; h *= 16777619u; }
    return h;
}
static char g_bl_state[16] = "locked";
static void bl_write(const char *state) {
    char chk[65];
    bl_sha(state, chk);
    char buf[192];
    int n = snprintf(buf, sizeof(buf), "state=%s\ncheck=%s\nversion=2\n", state, chk);
    int f = open(BL_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (f >= 0) { ssize_t r = write(f, buf, (size_t)n); (void)r; close(f); }
    snprintf(g_bl_state, sizeof(g_bl_state), "%s", state);
}
static void bl_init(void) {
    FILE *f = fopen(BL_PATH, "r");
    if (!f) { bl_write("locked"); logmsg("bootloader: LOCKED (first boot)"); return; }
    char line[128], state[16] = "", check[96] = "";
    while (fgets(line, sizeof(line), f)) {
        trim(line);
        if (strncmp(line, "state=", 6) == 0) snprintf(state, sizeof(state), "%s", line + 6);
        else if (strncmp(line, "check=", 6) == 0) snprintf(check, sizeof(check), "%s", line + 6);
    }
    fclose(f);
    char want[80];
    bl_sha(state, want);
    int valid = state[0] && strcmp(check, want) == 0;
    if (!valid && state[0] && strlen(check) == 8) {
        /* legacy v1 FNV checksum: migrate to SHA-256 if it verifies */
        char w1[16];
        snprintf(w1, sizeof(w1), "%08x", bl_checksum_v1(state));
        if (strcmp(check, w1) == 0) {
            bl_write(state);
            logmsg("bootloader: v1 state file migrated to SHA-256 (%s)", state);
            return;
        }
    }
    if (!valid || (strcmp(state, "locked") && strcmp(state, "unlocked"))) {
        logmsg("bootloader: TAMPER DETECTED — third-party unlock state is invalid; wiping user data");
        run_sh("rm -rf /data/home/* /data/var/lib/aet/* /data/var/cache/aet/* /data/ovl/upper/home/* /data/ovl/upper/var/lib/aet/* /data/ovl/upper/var/cache/aet/* 2>/dev/null");
        bl_write("locked");
        sync();
        logmsg("bootloader: data wiped, state reset to LOCKED");
        return;
    }
    snprintf(g_bl_state, sizeof(g_bl_state), "%s", state);
    logmsg("bootloader: %s", strcmp(state, "unlocked") == 0 ? "UNLOCKED" : "LOCKED");
}
static void grant_display_access(void) {
    /* Security: display and input devices are NOT world-readable/writable any more.
     * They start root-only (0600); aurora-login hands fb0 / dri / input events to the
     * logged-in desktop user (chown uid, 0600) right before dropping privileges, so
     * sandboxed apps (uid 10000+) cannot read the keyboard or scrape the screen. */
    static const char *rdevs[] = { "/dev/fb0", "/dev/dri/card0", "/dev/dri/card1",
                                   "/dev/console", "/dev/tty0", "/dev/tty1", NULL };
    for (int i = 0; rdevs[i]; i++) {
        chown(rdevs[i], 0, 0);
        chmod(rdevs[i], 0600);
    }
    chmod("/run", 0755);
    chown("/run", 0, 0);
    chmod("/tmp", 01777);
    DIR *d = opendir("/dev/input");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (strncmp(de->d_name, "event", 5) != 0) continue;
            char p[160];
            snprintf(p, sizeof(p), "/dev/input/%s", de->d_name);
            chown(p, 0, 0);
            chmod(p, 0600);
        }
        closedir(d);
    }
}
static void setup_home_perms(void) {
    FILE *uf = fopen("/etc/aether/users.conf", "r");
    if (uf) {
        char uline[128];
        while (fgets(uline, sizeof(uline), uf)) {
            trim(uline);
            if (!uline[0] || uline[0] == '#') continue;
            char un[24] = ""; int uid = 0;
            if (sscanf(uline, "%23[^:]:%d", un, &uid) == 2 && un[0] && uid > 0) {
                char hd[128];
                snprintf(hd, sizeof(hd), "/home/%s", un);
                mkdir_p(hd, 0755);
                chown(hd, uid, uid);
            }
        }
        fclose(uf);
    }
    mkdir_p("/home/aether", 0755);
    chown("/home/aether", 2000, 2000);
    mkdir_p("/home/aether/.apps", 0711);
    chown("/home/aether/.apps", 2000, 2000);
    chmod("/home/aether/.apps", 0711); /* audit M3: no directory listing by other uids */
}

/* ---------------- modules (/data/aether_modules/<id>/) ----------------
 * module.prop (id/name/version/description) + optional post-fs-data.sh (sync)
 * + optional service.sh (background). A "disabled" file disables the module. */
static void run_modules(void) {
    DIR *d = opendir("/data/aether_modules");
    if (!d) return;
    int loaded = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (de->d_name[0] == '.') continue;
        char dir[300];
        snprintf(dir, sizeof(dir), "/data/aether_modules/%s", de->d_name);
        char flag[340];
        snprintf(flag, sizeof(flag), "%s/disabled", dir);
        if (path_exists(flag)) { logmsg("module %s: disabled", de->d_name); continue; }
        char sh[360], cmd[520];
        snprintf(sh, sizeof(sh), "%s/post-fs-data.sh", dir);
        if (path_exists(sh)) {
            snprintf(cmd, sizeof(cmd), "sh '%s' >/dev/null 2>&1", sh);
            run_sh(cmd);
        }
        snprintf(sh, sizeof(sh), "%s/service.sh", dir);
        if (path_exists(sh)) {
            pid_t p = fork();
            if (p == 0) {
                setsid();
                int dn = open("/dev/null", O_RDONLY);
                if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
                int lg = open("/var/log/modules.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
                if (lg >= 0) { dup2(lg, 1); dup2(lg, 2); if (lg > 2) close(lg); }
                execl("/bin/sh", "sh", sh, (char *)NULL);
                _exit(127);
            }
        }
        loaded++;
        logmsg("module %s: loaded", de->d_name);
    }
    closedir(d);
    if (!loaded) logmsg("modules: none active");
}

static void start_network(void) {
    if (access("/etc/aether/net-start.sh", X_OK) != 0) {
        logmsg("aetherd: no network script");
        return;
    }
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
        int lg = open("/var/log/net.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (lg >= 0) { dup2(lg, 1); dup2(lg, 2); if (lg > 2) close(lg); }
        execl("/bin/sh", "sh", "/etc/aether/net-start.sh", (char *)NULL);
        _exit(127);
    }
}

static void setup_mounts(void) {
    do_mount("proc", "/proc", "proc", 0);
    do_mount("sysfs", "/sys", "sysfs", 0);
    do_mount("devtmpfs", "/dev", "devtmpfs", 0);
    do_mount("devpts", "/dev/pts", "devpts", 0);
    do_mount("tmpfs", "/run", "tmpfs", 0);
    do_mount("tmpfs", "/tmp", "tmpfs", 0);
    chmod("/tmp", 01777);
    mkdir_p("/dev/shm", 0755);
    mkdir_p("/var/log", 0755);
}

static char *read_whole(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    static char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    buf[n] = 0;
    fclose(f);
    return buf;
}

static void trim(char *s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' || s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}

static void detect_runlevel(void) {
    char *cmdline = read_whole("/proc/cmdline");
    if (cmdline) {
        char *p = strstr(cmdline, "aether.runlevel=");
        if (p) {
            p += strlen("aether.runlevel=");
            int i = 0;
            while (*p && *p != ' ' && *p != '\n' && i < 31) g_runlevel[i++] = *p++;
            g_runlevel[i] = 0;
            return;
        }
    }
    char *rl = read_whole("/etc/aether/runlevel");
    if (rl) {
        trim(rl);
        if (*rl) snprintf(g_runlevel, sizeof(g_runlevel), "%s", rl);
    }
}

static pid_t spawn_sh(const char *cmdline, const char *env_home, const char *env_user) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        setsid();
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) { dup2(devnull, 0); dup2(devnull, 1); dup2(devnull, 2); if (devnull > 2) close(devnull); }
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        setenv("HOME", env_home ? env_home : "/root", 1);
        setenv("USER", env_user ? env_user : "root", 1);
        setenv("LOGNAME", env_user ? env_user : "root", 1);
        setenv("TERM", "linux", 1);
        setenv("LANG", "C.UTF-8", 1);
        setenv("AETHER_SESSION", "1", 1);
        execl("/bin/sh", "sh", "-c", cmdline, (char *)NULL);
        logmsg("aetherd: cannot exec %s: %s", cmdline, strerror(errno));
        _exit(127);
    }
    return pid;
}

static void start_services(void) {
    char *conf = read_whole("/etc/aether/services.conf");
    if (!conf) return;
    char *save = NULL;
    for (char *line = strtok_r(conf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        trim(line);
        if (!*line || line[0] == '#') continue;
        char *colon = strchr(line, ':');
        if (!colon) continue;
        *colon = 0;
        if (nsvc >= MAX_SERVICES) break;
        Service *s = &svcs[nsvc++];
        memset(s, 0, sizeof(*s));
        snprintf(s->name, sizeof(s->name), "%s", line);
        snprintf(s->cmd, sizeof(s->cmd), "%s", colon + 1);
        s->pid = spawn_sh(s->cmd, "/root", "root");
        s->last_start = time(NULL);
        logmsg("aetherd: service %s started (pid %d)", s->name, (int)s->pid);
    }
}

/* /system is the read-only system area (preinstalled apps + core components).
 * An external system device is preferred; otherwise the initramfs-baked /system
 * is bind-remounted read-only so packages installed by aet can never modify it. */
static void setup_system_ro(void) {
    static const char *cands[] = { "/dev/vdc", "/dev/vdc1", "/dev/sdc", "/dev/sdc1", NULL };
    mkdir_p("/system", 0755);
    for (int i = 0; cands[i]; i++) {
        if (!path_exists(cands[i])) continue;
        /* mount rw first so the SELinux labels can be written (enforcing safety),
         * recursive file_contexts pass, then remount read-only */
        if (mount(cands[i], "/system", "ext4", 0, NULL) == 0) {
            int n = selinux_label_tree("/system");
            if (mount(NULL, "/system", NULL, MS_REMOUNT | MS_RDONLY, NULL) != 0)
                logmsg("aetherd: WARNING: /system %s remount-ro failed: %s", cands[i], strerror(errno));
            logmsg("aetherd: /system mounted read-only from %s (%d labels applied)", cands[i], n);
            return;
        }
    }
    if (mount("/system", "/system", NULL, MS_BIND, NULL) == 0 &&
        mount(NULL, "/system", NULL, MS_BIND | MS_REMOUNT | MS_RDONLY, NULL) == 0) {
        logmsg("aetherd: /system is read-only (system area protected)");
    } else {
        logmsg("aetherd: WARNING: /system could not be remounted read-only: %s", strerror(errno));
    }
}

static int boot_has(const char *key) {
    char *cmd = read_whole("/proc/cmdline");
    return cmd && strstr(cmd, key) != NULL;
}

static void write_motd(void) {
    int desktop = (strcmp(g_runlevel, "desktop") == 0);
    char buf[640];
    snprintf(buf, sizeof(buf),
        "\n  AETHER LINUX 2.8.0 \"Vega\"\n  ----------------------------\n"
        "  %s\n"
        "  aetherctl status      init control\n"
        "  aet list              installed packages\n"
        "  aet update            refresh remote sources (official + community)\n"
        "  aet install <name>    install a package\n"
        "  abcc / avm / aot      AetherRT bytecode toolchain\n"
        "  %s\n",
        desktop ? "Desktop is running (Aurora Desktop)." : "Shell runlevel (no desktop). Start it with: aetherctl runlevel desktop",
        desktop ? "Reboot and pick the \"(shell)\" entry for a root shell." : "Run 'aetherctl runlevel desktop' to return to Aurora Desktop.");
    int f = open("/etc/motd", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (f >= 0) { ssize_t r = write(f, buf, strlen(buf)); (void)r; close(f); }
}

/* SELinux: request the domain the next execve() should run in.
 * Writing to /proc/self/attr/exec is the kernel's setexeccon interface (no libselinux needed).
 * Returns 0 on success, -1 silently when SELinux is disabled/not mounted. */
static int selinux_setexeccon(const char *type) {
    char ctx[128];
    snprintf(ctx, sizeof(ctx), "system_u:system_r:%s", type);
    int fd = open("/proc/self/attr/exec", O_WRONLY);
    if (fd < 0) return -1;
    ssize_t n = write(fd, ctx, strlen(ctx));
    close(fd);
    return n == (ssize_t)strlen(ctx) ? 0 : -1;
}
/* Switch the current process (single threaded) into another domain via
 * /proc/self/attr/current; used once by PID 1 to enter init_t after loading
 * the policy (a non-MLS policy takes no ":s0" suffix). */
static int selinux_setcurrent(const char *type) {
    char ctx[128];
    snprintf(ctx, sizeof(ctx), "system_u:system_r:%s", type);
    int fd = open("/proc/self/attr/current", O_WRONLY);
    if (fd < 0) return -1;
    ssize_t n = write(fd, ctx, strlen(ctx));
    close(fd);
    return n == (ssize_t)strlen(ctx) ? 0 : -1;
}

static void start_desktop(void) {
    if (g_desktop_pid > 0) return;
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int devnull = open("/dev/null", O_RDONLY);
        if (devnull >= 0) { dup2(devnull, 0); if (devnull > 2) close(devnull); }
        int log = open("/var/log/aurora-desktop.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
        if (log >= 0) { dup2(log, 1); dup2(log, 2); if (log > 2) close(log); }
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        setenv("HOME", "/home/aether", 1);
        setenv("USER", "aether", 1);
        setenv("LOGNAME", "aether", 1);
        setenv("TERM", "linux", 1);
        setenv("LANG", "C.UTF-8", 1);
        setenv("XDG_CONFIG_HOME", "/home/aether/.config", 1);
        if (boot_has("aether.mobile=1")) setenv("AURORA_MOBILE", "1", 1);
        if (boot_has("aether.nav=buttons")) setenv("AURORA_NAV", "buttons", 1);
        else if (boot_has("aether.nav=gesture")) setenv("AURORA_NAV", "gesture", 1);
        selinux_setexeccon("desktop_t");
        if (!boot_has("aether.nologin=1") && access("/usr/bin/aurora-login", X_OK) == 0)
            execl("/usr/bin/aurora-login", "aurora-login", (char *)NULL);
        execl("/usr/bin/aurora-desktop", "aurora-desktop", (char *)NULL);
        execl("/bin/sh", "sh", "-c", "echo 'aetherd: aurora-desktop not found'; exec sh", (char *)NULL);
        _exit(127);
    }
    g_desktop_pid = pid;
    logmsg("aetherd: runlevel=desktop, aurora-desktop pid %d (%s)", (int)pid,
           boot_has("aether.mobile=1") ? "phone mode" : "desktop mode");
}

static void start_shell(void) {
    pid_t pid = fork();
    if (pid == 0) {
        setsid();
        int tty = open("/dev/tty1", O_RDWR);
        if (tty < 0) tty = open("/dev/console", O_RDWR);
        if (tty >= 0) {
            ioctl(tty, TIOCSCTTY, 0);
            dup2(tty, 0); dup2(tty, 1); dup2(tty, 2);
            if (tty > 2) close(tty);
        }
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        setenv("HOME", "/root", 1);
        setenv("USER", "root", 1);
        setenv("TERM", "linux", 1);
        setenv("LANG", "C.UTF-8", 1);
        selinux_setexeccon("shell_t");
        execl("/bin/sh", "sh", "-l", (char *)NULL);
        _exit(127);
    }
    g_shell_pid = pid;
    logmsg("aetherd: runlevel=%s, root shell pid %d on tty1", g_runlevel, (int)pid);
}

static void start_runlevel(void) {
    if (strcmp(g_runlevel, "desktop") == 0) start_desktop();
    else start_shell();
}

static void kill_pid(pid_t *pid, int sig) {
    if (*pid > 0) { kill(*pid, sig); *pid = 0; }
}

static void set_runlevel(const char *rl) {
    snprintf(g_runlevel, sizeof(g_runlevel), "%s", rl);
    kill_pid(&g_desktop_pid, SIGTERM);
    kill_pid(&g_shell_pid, SIGTERM);
    start_runlevel();
    logmsg("aetherd: switched to runlevel %s", g_runlevel);
    write_motd();
}

static void soft_reboot(void) {
    logmsg("aetherd: soft reboot (restarting desktop layer, kernel stays up)");
    kill_pid(&g_desktop_pid, SIGTERM);
    kill_pid(&g_shell_pid, SIGTERM);
    start_runlevel();
}

/* ---------------- peer authentication (SO_PEERCRED) ----------------
 * The control socket is 0666 (local IPC; every command is authenticated by the
 * kernel-reported SO_PEERCRED uid, never by filesystem permissions alone):
 *   uid 0          : full control (root shell / aetherctl as root)
 *   logged-in uid  : the console desktop session user recorded in
 *                    /run/aether-login.uid by aurora-login (root-written, 0644).
 *                    A desktop session that never logged in (aether.nologin=1)
 *                    runs as root -> covered by uid 0 above.
 *   any other uid (e.g. sandbox apps 10000+): read-only status/ping/list/bl-status.
 * (Up to 2.8.0 the socket was 0600 root-only and 2000-9999 were blanket-trusted;
 *  a logged-in desktop user (uid 2000) could not connect at all while any
 *  2000-9999 uid could administer if it did. 2.8.0 fixes both.) */
static int peer_uid(int fd) {
    struct ucred cr;
    socklen_t cl = sizeof(cr);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &cl) != 0) return -1;
    return (int)cr.uid;
}
static int active_login_uid(void) {
    int f = open(AETHER_LOGIN_UID_FILE, O_RDONLY | O_CLOEXEC);
    if (f < 0) return -1;
    char b[32];
    ssize_t n = read(f, b, sizeof(b) - 1);
    close(f);
    if (n <= 0) return -1;
    b[n] = 0;
    int u = atoi(b);
    return (u >= 2000 && u < 10000) ? u : -1;
}
static int peer_can_admin(int uid) {
    if (uid == 0) return 1;
    int a = active_login_uid();
    return a > 0 && uid == a;
}

/* /var/lib/aet/permissions.db line format: pkg|perm|1|<fingerprint>
 * Only aetherd (root) writes it; a grant is bound to the fingerprint of the
 * installed package (pkgfp.db) so reinstalling a different package with the
 * same id invalidates the old grant. */
static void perm_db_set(const char *pkg, const char *perm, int on) {
    char fp[80] = "";
    FILE *ff = (strncmp(pkg, "shared:", 7) == 0) ? NULL : fopen("/var/lib/aet/pkgfp.db", "r");
    if (ff) {
        char line[256];
        while (fgets(line, sizeof(line), ff)) {
            char *b = strchr(line, '|');
            if (!b) continue;
            *b = 0;
            if (strcmp(line, pkg) == 0) {
                size_t l = strlen(b + 1);
                while (l > 0 && (b[1 + l - 1] == '\n' || b[1 + l - 1] == '\r')) b[1 + (--l)] = 0;
                snprintf(fp, sizeof(fp), "%.64s", b + 1);
                break;
            }
        }
        fclose(ff);
    }
    static char keep[8192];
    size_t kl = 0;
    keep[0] = 0;
    FILE *f = fopen("/var/lib/aet/permissions.db", "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof(line), f)) {
            char cp[256];
            snprintf(cp, sizeof(cp), "%s", line);
            char *b1 = strchr(cp, '|');
            if (!b1) continue;
            *b1 = 0;
            char *b2 = strchr(b1 + 1, '|');
            if (!b2) continue;
            *b2 = 0;
            if (strcmp(cp, pkg) == 0 && strcmp(b1 + 1, perm) == 0) continue;
            size_t l = strlen(line);
            if (kl + l + 1 < sizeof(keep)) { memcpy(keep + kl, line, l); kl += l; }
        }
        fclose(f);
    }
    if (on && kl + strlen(pkg) + strlen(perm) + strlen(fp) + 16 < sizeof(keep))
        kl += (size_t)snprintf(keep + kl, sizeof(keep) - kl, "%s|%s|1|%s\n", pkg, perm, fp);
    keep[kl] = 0;
    mkdir_p("/var/lib/aet", 0755);
    int wf = open("/var/lib/aet/permissions.db", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (wf >= 0) { ssize_t r = write(wf, keep, kl); (void)r; close(wf); chmod("/var/lib/aet/permissions.db", 0644); }
}
/* package key: <pkg> or "shared:<account>" (shared-account group) */
static int pkgkey_ok(const char *pkg) {
    if (!pkg || !pkg[0]) return 0;
    if (strncmp(pkg, "shared:", 7) == 0) pkg += 7;
    if (!pkg[0] || strstr(pkg, "..") || strcmp(pkg, ".") == 0) return 0;
    for (const char *q = pkg; *q; q++)
        if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_' || *q == '-')) return 0;
    return 1;
}
static void rm_rf_path(const char *path) {
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(path);
        if (d) {
            struct dirent *de;
            while ((de = readdir(d))) {
                if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
                char sub[700];
                snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
                rm_rf_path(sub);
            }
            closedir(d);
        }
        rmdir(path);
    } else unlink(path);
}
/* run aet (root) and capture its combined output */
static int run_aet_capture(char **args, char *out, size_t osz) {
    int pfd[2];
    if (pipe(pfd) != 0) return -1;
    pid_t pid = fork();
    if (pid == 0) {
        close(pfd[0]);
        dup2(pfd[1], 1); dup2(pfd[1], 2); close(pfd[1]);
        int dn = open("/dev/null", O_RDONLY);
        if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
        char *av[8]; int ai = 0;
        av[ai++] = "aet";
        for (int i = 0; args[i] && ai < 7; i++) av[ai++] = args[i];
        av[ai] = NULL;
        execv("/usr/bin/aet", av);
        execv("/system/bin/aet", av);
        _exit(127);
    }
    close(pfd[1]);
    size_t off = 0; char b[256]; ssize_t n;
    if (out && osz) out[0] = 0;
    while ((n = read(pfd[0], b, sizeof(b))) > 0) {
        if (out && off + (size_t)n < osz - 1) { memcpy(out + off, b, (size_t)n); off += (size_t)n; out[off] = 0; }
    }
    close(pfd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : 1;
}
/* allocate the smallest free app UID in 10000..59999 (mirrors aet install) */
static int aetherd_uid_alloc(const char *key) {
    if (!pkgkey_ok(key)) return 0;
    int lfd = open("/var/lib/aet/uids.db", O_RDWR | O_CREAT, 0644);
    if (lfd >= 0) flock(lfd, LOCK_EX);
    mkdir_p("/var/lib/aet", 0755);
    static unsigned char used[50000];
    memset(used, 0, sizeof(used));
    int found = 0;
    char line[200];
    FILE *f = fopen("/var/lib/aet/uids.db", "r");
    if (f) {
        while (fgets(line, sizeof(line), f)) {
            char *b = strchr(line, '|');
            if (!b) continue;
            *b = 0;
            int u = atoi(b + 1);
            if (u >= 10000 && u <= 59999) used[u - 10000] = 1;
            if (strcmp(line, key) == 0) found = u;
        }
        fclose(f);
    }
    if (found < 10000 || found > 59999) {
        found = 0;
        for (int i = 0; i < 50000; i++) if (!used[i]) { found = 10000 + i; break; }
        if (found) {
            f = fopen("/var/lib/aet/uids.db", "a");
            if (f) { fprintf(f, "%s|%d\n", key, found); fclose(f); }
        }
    }
    if (lfd >= 0) { flock(lfd, LOCK_UN); close(lfd); }
    return found;
}
static void apphome_prepare(const char *pkg, int uid) {
    if (uid < 10000 || uid > 59999) return;
    if (!pkgkey_ok(pkg)) return;
    mkdir_p("/home/aether/.apps", 0711);
    chown("/home/aether/.apps", 2000, 2000);
    chmod("/home/aether/.apps", 0711); /* traverse-only: sandbox apps cannot list other app ids */
    char dir[300];
    if (strncmp(pkg, "shared:", 7) == 0) {
        mkdir_p("/home/aether/.apps/shared", 0711);
        chown("/home/aether/.apps/shared", 2000, 2000);
        chmod("/home/aether/.apps/shared", 0711);
        snprintf(dir, sizeof(dir), "/home/aether/.apps/shared/%s", pkg + 7);
    } else {
        snprintf(dir, sizeof(dir), "/home/aether/.apps/%s", pkg);
    }
    mkdir_p(dir, 0700);
    chown(dir, uid, uid);
    chmod(dir, 0700);
}

static void handle_client(int fd) {
    /* The socket is world-connectable and handled synchronously by PID 1:
     * never let a silent or slow client block init forever. */
    struct timeval tv = { 5, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    char buf[2048];
    ssize_t n = read(fd, buf, sizeof(buf) - 1);
    if (n <= 0) { close(fd); return; }
    buf[n] = 0;
    trim(buf);
    char out[4096];
    out[0] = 0;
    int puid = peer_uid(fd);
    if (puid < 0) { snprintf(out, sizeof(out), "error: cannot verify peer credentials\n"); goto reply; }
    if (strcmp(buf, "status") == 0 || strcmp(buf, "ping") == 0) {
        snprintf(out, sizeof(out),
                 "aetherd: running\npid: %d\nrunlevel: %s\nservices: %d\ndesktop_pid: %d\n",
                 (int)getpid(), g_runlevel, nsvc, (int)g_desktop_pid);
    } else if (strcmp(buf, "list") == 0) {
        size_t off = 0;
        for (int i = 0; i < nsvc && off < sizeof(out) - 128; i++) {
            int w = snprintf(out + off, sizeof(out) - off, "%s %s pid=%d restarts=%d\n",
                             svcs[i].name, svcs[i].pid > 0 ? "running" : "stopped", (int)svcs[i].pid, svcs[i].restarts);
            if (w < 0 || (size_t)w >= sizeof(out) - off) break;
            off += (size_t)w;
        }
        if (!off) snprintf(out, sizeof(out), "no services configured\n");
    } else if (strncmp(buf, "start ", 6) == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        const char *nm = buf + 6;
        int found = 0;
        for (int i = 0; i < nsvc; i++) if (strcmp(svcs[i].name, nm) == 0) {
            if (svcs[i].pid <= 0) { svcs[i].pid = spawn_sh(svcs[i].cmd, "/root", "root"); svcs[i].last_start = time(NULL); }
            snprintf(out, sizeof(out), "ok %s pid=%d\n", nm, (int)svcs[i].pid);
            found = 1;
        }
        if (!found) snprintf(out, sizeof(out), "error: no such service '%s'\n", nm);
    } else if (strncmp(buf, "stop ", 5) == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        const char *nm = buf + 5;
        int found = 0;
        for (int i = 0; i < nsvc; i++) if (strcmp(svcs[i].name, nm) == 0) {
            if (svcs[i].pid > 0) { kill(svcs[i].pid, SIGTERM); svcs[i].pid = 0; }
            snprintf(out, sizeof(out), "ok %s stopped\n", nm);
            found = 1;
        }
        if (!found) snprintf(out, sizeof(out), "error: no such service '%s'\n", nm);
    } else if (strcmp(buf, "soft-reboot") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        soft_reboot();
        snprintf(out, sizeof(out), "ok soft-reboot\n");
    } else if (strcmp(buf, "bl-status") == 0) {
        snprintf(out, sizeof(out), "%s\n", g_bl_state);
    } else if (strcmp(buf, "unlock-bootloader") == 0) {
        /* the desktop session user (2000..9999) is accepted: aurora-bl asks for confirmation */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        bl_write("unlocked");
        logmsg("bootloader: officially unlocked by user (data preserved)");
        snprintf(out, sizeof(out), "ok bootloader=unlocked (data preserved)\n");
    } else if (strcmp(buf, "relock-bootloader") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        bl_write("locked");
        logmsg("bootloader: re-locked by user");
        snprintf(out, sizeof(out), "ok bootloader=locked\n");
    } else if (strncmp(buf, "runlevel ", 9) == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        set_runlevel(buf + 9);
        snprintf(out, sizeof(out), "ok runlevel=%s\n", g_runlevel);
    } else if (strcmp(buf, "reboot") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        snprintf(out, sizeof(out), "rebooting...\n");
        ssize_t r = write(fd, out, strlen(out)); (void)r;
        sync(); close(fd);
        logmsg("aetherd: reboot requested");
        reboot(RB_AUTOBOOT);
        exit(0);
    } else if (strcmp(buf, "poweroff") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        snprintf(out, sizeof(out), "powering off...\n");
        ssize_t r = write(fd, out, strlen(out)); (void)r;
        sync(); close(fd);
        logmsg("aetherd: poweroff requested");
        reboot(RB_POWER_OFF);
        exit(0);
    } else if (strncmp(buf, "perm-set ", 9) == 0) {
        /* perm-set <pkg> <perm> <1|0> -- desktop user only; sandboxed apps cannot change permissions */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char pkg[128] = "", perm[32] = "", val[8] = "";
        if (sscanf(buf + 9, "%127s %31s %7s", pkg, perm, val) >= 2) {
            int bad = !pkgkey_ok(pkg);
            for (const char *q = perm; *q; q++) if (!((*q >= 'a' && *q <= 'z') || *q == '_')) bad = 1;
            if (bad) snprintf(out, sizeof(out), "error: invalid package/permission name\n");
            else {
                int on = atoi(val) != 0;
                perm_db_set(pkg, perm, on);
                logmsg("aetherd: perm-set %s %s=%d by uid %d", pkg, perm, on, puid);
                snprintf(out, sizeof(out), "ok %s %s=%d\n", pkg, perm, on);
            }
        } else snprintf(out, sizeof(out), "usage: perm-set <pkg> <perm> <1|0>\n");
    } else if (strncmp(buf, "apphome ", 8) == 0) {
        /* apphome <pkg> <uid> -- creates /home/aether/.apps/<pkg> owned by the sandbox uid */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char pkg[128] = ""; int auid = 0;
        if (sscanf(buf + 8, "%127s %d", pkg, &auid) == 2) {
            apphome_prepare(pkg, auid);
            snprintf(out, sizeof(out), "ok apphome %s %d\n", pkg, auid);
        } else snprintf(out, sizeof(out), "usage: apphome <pkg> <uid>\n");
    } else if (strncmp(buf, "uninstall ", 10) == 0) {
        /* uninstall <pkg> -- desktop user only; runs `aet remove <pkg>` as root */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char pkg[128] = "";
        if (sscanf(buf + 10, "%127s", pkg) == 1 && pkgkey_ok(pkg) && strncmp(pkg, "shared:", 7) != 0) {
            char cap[1400] = "";
            char *av[3] = { "remove", pkg, NULL };
            int r = run_aet_capture(av, cap, sizeof(cap));
            logmsg("aetherd: uninstall %s -> %s (uid %d)", pkg, r == 0 ? "ok" : "failed", puid);
            snprintf(out, sizeof(out), "%s %s\n%.1100s", r == 0 ? "ok" : "error", r == 0 ? "uninstalled" : "uninstall failed", cap);
        } else snprintf(out, sizeof(out), "usage: uninstall <pkg>\n");
    } else if (strncmp(buf, "sysinstall ", 11) == 0) {
        /* sysinstall /dev/<disk> -- runs aether-sysinstall.sh as root */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char dev[64] = "";
        int dev_ok = 0;
        if (sscanf(buf + 11, "%63s", dev) == 1 && strncmp(dev, "/dev/", 5) == 0 && !strstr(dev, "..")) {
            dev_ok = 1;
            for (const char *q = dev; *q; q++)
                if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_' || *q == '-' || *q == '/')) dev_ok = 0;
        }
        if (dev_ok) {
            char cap[2600] = "";
            int pfd2[2];
            if (pipe(pfd2) == 0) {
                pid_t pp = fork();
                if (pp == 0) {
                    close(pfd2[0]);
                    dup2(pfd2[1], 1); dup2(pfd2[1], 2); close(pfd2[1]);
                    int dn = open("/dev/null", O_RDONLY);
                    if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
                    execl("/bin/sh", "sh", "/usr/share/aether/sysinstall.sh", dev, (char *)NULL);
                    _exit(127);
                }
                close(pfd2[1]);
                size_t off = 0; char b[256]; ssize_t r;
                while ((r = read(pfd2[0], b, sizeof(b))) > 0) {
                    if (off + (size_t)r < sizeof(cap) - 1) { memcpy(cap + off, b, (size_t)r); off += (size_t)r; }
                }
                cap[off] = 0;
                close(pfd2[0]);
                int st = 0;
                if (pp > 0) waitpid(pp, &st, 0);
                int ok = (pp > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
                logmsg("aetherd: sysinstall %s -> %s (uid %d)", dev, ok ? "ok" : "failed", puid);
                snprintf(out, sizeof(out), "%s %s\n%.2300s", ok ? "ok" : "error", ok ? "installed" : "sysinstall failed", cap);
            } else snprintf(out, sizeof(out), "error: pipe failed\n");
        } else snprintf(out, sizeof(out), "error: usage: sysinstall /dev/<disk>\n");
    } else if (strncmp(buf, "mod-disable ", 12) == 0 || strncmp(buf, "mod-enable ", 11) == 0) {
        /* Root Manager module toggles: mod-disable <id> / mod-enable <id> */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        int dis = (strncmp(buf, "mod-disable ", 12) == 0);
        const char *id = buf + (dis ? 12 : 11);
        if (pkgkey_ok(id) && !strchr(id, ' ') && !strchr(id, '\n')) {
            char dir[300], flag[340];
            snprintf(dir, sizeof(dir), "/data/aether_modules/%s", id);
            snprintf(flag, sizeof(flag), "%s/disabled", dir);
            if (dis) {
                if (access(dir, F_OK) == 0) { int f = open(flag, O_WRONLY | O_CREAT, 0644); if (f >= 0) close(f); }
            } else unlink(flag);
            logmsg("aetherd: module %s %s (by uid %d)", id, dis ? "disabled" : "enabled", puid);
            snprintf(out, sizeof(out), "ok mod %s %s\n", id, dis ? "disabled" : "enabled");
        } else snprintf(out, sizeof(out), "usage: mod-disable <id> | mod-enable <id>\n");
    } else if (strcmp(buf, "mod-install-sample") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        mkdir_p("/data/aether_modules", 0755);
        rm_rf_path("/data/aether_modules/sample");
        pid_t pp = fork();
        if (pp == 0) {
            execl("/bin/cp", "cp", "-a", "/usr/share/aether/modules/sample", "/data/aether_modules/sample", (char *)NULL);
            _exit(127);
        }
        int st = 0;
        if (pp > 0) waitpid(pp, &st, 0);
        int ok = (pp > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0);
        snprintf(out, sizeof(out), "%s mod-install-sample\n", ok ? "ok" : "error: sample module copy failed");
    } else if (strncmp(buf, "app-launch ", 11) == 0) {
        /* app-launch <pkg> <uid> <homekey> <exec_len> <sock>\n<exec>
         * Launches a sandboxed app under its own UID (10000..59999), or as root (uid 0)
         * only if the Root Manager granted "root" to the package. The desktop runs as an
         * unprivileged user and cannot setuid() by itself. */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char pkg[128] = "", hkey[128] = "", sockp[96] = "";
        int auid = -1;
        size_t xl = 0;
        if (sscanf(buf + 11, "%127s %d %127s %zu %95s", pkg, &auid, hkey, &xl, sockp) == 5) {
            const char *x = strchr(buf, '\n');
            int sock_ok = (sockp[0] == '/' && strlen(sockp) < 90 && !strstr(sockp, ".."));
            for (const char *q = sockp; sock_ok && *q; q++)
                if (!((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '.' || *q == '_' || *q == '-' || *q == '/')) sock_ok = 0;
            if (x && sock_ok && (auid == 0 || (auid >= 10000 && auid <= 59999)) &&
                pkgkey_ok(pkg) && strncmp(pkg, "shared:", 7) != 0 && pkgkey_ok(hkey) &&
                xl > 0 && xl <= 1500 && strlen(x + 1) >= xl) {
                int allowed = (auid != 0);
                if (auid == 0) {
                    /* The root grant is bound to the installed package's fingerprint:
                     * reinstalling a different package under the same id must not
                     * inherit it. */
                    char curfp[80] = "", pline[256], want[256];
                    FILE *ff = fopen("/var/lib/aet/pkgfp.db", "r");
                    if (ff) {
                        char fl[256];
                        while (fgets(fl, sizeof(fl), ff)) {
                            char *b = strchr(fl, '|');
                            if (!b) continue;
                            *b = 0;
                            if (strcmp(fl, pkg) == 0) {
                                char *v = b + 1;
                                size_t l = strlen(v);
                                while (l > 0 && (v[l-1] == '\n' || v[l-1] == '\r')) v[--l] = 0;
                                snprintf(curfp, sizeof(curfp), "%s", v);
                                break;
                            }
                        }
                        fclose(ff);
                    }
                    snprintf(want, sizeof(want), "%s|root|1|%s", pkg, curfp);
                    size_t wl = strlen(want);
                    FILE *pf = fopen("/var/lib/aet/permissions.db", "r");
                    if (pf) {
                        while (fgets(pline, sizeof(pline), pf)) {
                            if (strncmp(pline, want, wl) != 0) continue;
                            char e = pline[wl];
                            if (e == '\n' || e == '\r' || e == 0) { allowed = 1; break; }
                        }
                        fclose(pf);
                    }
                }
                if (allowed) {
                    char home[300];
                    if (auid == 0) snprintf(home, sizeof(home), "/home/aether");
                    else if (strncmp(hkey, "shared:", 7) == 0) snprintf(home, sizeof(home), "/home/aether/.apps/shared/%s", hkey + 7);
                    else snprintf(home, sizeof(home), "/home/aether/.apps/%s", hkey);
                    char xcmd[1600];
                    snprintf(xcmd, sizeof(xcmd), "%.*s", (int)xl, x + 1);
                    pid_t pid = fork();
                    if (pid == 0) {
                        setsid();
                        int dn = open("/dev/null", O_RDONLY);
                        if (dn >= 0) { dup2(dn, 0); if (dn > 2) close(dn); }
                        int lg = open("/var/log/aurora-apps.log", O_WRONLY | O_CREAT | O_APPEND, 0644);
                        if (lg >= 0) { dup2(lg, 1); dup2(lg, 2); if (lg > 2) close(lg); }
                        setenv("HOME", home, 1);
                        setenv("USER", pkg, 1);
                        setenv("PATH", "/usr/local/bin:/usr/bin:/bin:/sbin:/usr/sbin", 1);
                        setenv("LANG", "C.UTF-8", 1);
                        setenv("AURORA_SOCK", sockp, 1);
                        if (auid == 0) setenv("AETHER_ROOTED", "1", 1);
                        /* sandboxed apps run in app_t (SELinux) as well as their own UID */
                        if (auid > 0) selinux_setexeccon("app_t");
                        if (auid > 0 && (setgid(auid) != 0 || setuid(auid) != 0)) {
                            fprintf(stderr, "aetherd: app-launch setuid(%s=%d) failed: %s\n", pkg, auid, strerror(errno));
                            _exit(127);
                        }
                        execl("/bin/sh", "sh", "-c", xcmd, (char *)NULL);
                        _exit(127);
                    }
                    logmsg("aetherd: app-launch %s uid=%d pid=%d (by uid %d)", pkg, auid, (int)pid, puid);
                    snprintf(out, sizeof(out), "ok app-launched %s uid=%d pid=%d\n", pkg, auid, (int)pid);
                } else snprintf(out, sizeof(out), "error: root access not granted for %s\n", pkg);
            } else snprintf(out, sizeof(out), "error: bad app-launch request\n");
        } else snprintf(out, sizeof(out), "error: usage: app-launch <pkg> <uid> <homekey> <len> <sock>\n<exec>\n");
    } else if (strncmp(buf, "pkg-install ", 12) == 0) {
        /* pkg-install <repo-name> -- store install by repository name (as root) */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char name[128] = "";
        if (sscanf(buf + 12, "%127s", name) == 1 && pkgkey_ok(name) && strncmp(name, "shared:", 7) != 0) {
            char cap[2600] = "";
            char *av[3] = { "install", name, NULL };
            int r = run_aet_capture(av, cap, sizeof(cap));
            logmsg("aetherd: pkg-install %s -> %s (uid %d)", name, r == 0 ? "ok" : "failed", puid);
            snprintf(out, sizeof(out), "%s %s\n%.2300s", r == 0 ? "ok" : "error", r == 0 ? "installed" : "install failed", cap);
        } else snprintf(out, sizeof(out), "error: usage: pkg-install <name>\n");
    } else if (strcmp(buf, "repo-upgrade") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char cap[2600] = "";
        char *av[3] = { "upgrade", "--all", NULL };
        int r = run_aet_capture(av, cap, sizeof(cap));
        snprintf(out, sizeof(out), "%s %s\n%.2300s", r == 0 ? "ok" : "error", r == 0 ? "upgraded" : "upgrade failed", cap);
    } else if (strcmp(buf, "ab-status") == 0 || strcmp(buf, "ab-rollback") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char cap[1500] = "";
        char *av[3] = { "ab", strcmp(buf, "ab-status") == 0 ? "status" : "rollback", NULL };
        int r = run_aet_capture(av, cap, sizeof(cap));
        snprintf(out, sizeof(out), "%s %s\n%.1200s", r == 0 ? "ok" : "error", r == 0 ? "done" : "failed", cap);
    } else if (strncmp(buf, "net-save ", 9) == 0 || strncmp(buf, "net-saveq ", 10) == 0) {
        int net_apply = (strncmp(buf, "net-saveq ", 10) != 0);
        const char *net_arg = net_apply ? buf + 9 : buf + 10;
        /* net-save mode|ip|netmask|gateway|dns|ssid|psk -- writes /etc/aether/net.conf (0600)
         * and applies it with net-start.sh (all as root). */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char f[7][96];
        int nf = 0;
        char *save = NULL;
        for (char *t = strtok_r((char *)net_arg, "|", &save); t && nf < 7; t = strtok_r(NULL, "|", &save))
            snprintf(f[nf++], sizeof(f[0]), "%s", t);
        if (nf == 7) {
            /* Values are written to a root-consumed config file and later embedded in
             * wpa_supplicant.conf: reject control characters (newline injection) and
             * quotes/backslashes. */
            int bad = 0;
            for (int i = 0; i < 7 && !bad; i++)
                for (const char *q = f[i]; *q; q++) {
                    unsigned char c = (unsigned char)*q;
                    if (c < 0x20 || c == 0x7f || c == '"' || c == '\\') { bad = 1; break; }
                }
            if (bad) { snprintf(out, sizeof(out), "error: invalid characters in network settings\n"); goto reply; }
            const char *keys[7] = { "mode", "ip", "netmask", "gateway", "dns", "wifi_ssid", "wifi_psk" };
            mkdir_p("/etc/aether", 0755);
            FILE *nfp = fopen("/etc/aether/net.conf", "w");
            if (nfp) {
                for (int i = 0; i < 7; i++) fprintf(nfp, "%s=%s\n", keys[i], f[i]);
                fclose(nfp);
                chmod("/etc/aether/net.conf", 0600);
                if (!net_apply) {
                    logmsg("aetherd: net-saveq by uid %d", puid);
                    snprintf(out, sizeof(out), "ok net saved\n");
                    goto reply;
                }
                char cap[1500] = "";
                int pfd2[2];
                if (pipe(pfd2) == 0) {
                    pid_t pp = fork();
                    if (pp == 0) {
                        close(pfd2[0]);
                        dup2(pfd2[1], 1); dup2(pfd2[1], 2); close(pfd2[1]);
                        execl("/bin/sh", "sh", "/etc/aether/net-start.sh", (char *)NULL);
                        _exit(127);
                    }
                    close(pfd2[1]);
                    size_t off = 0; char b[256]; ssize_t r;
                    while ((r = read(pfd2[0], b, sizeof(b))) > 0) {
                        if (off + (size_t)r < sizeof(cap) - 1) { memcpy(cap + off, b, (size_t)r); off += (size_t)r; }
                    }
                    cap[off] = 0;
                    close(pfd2[0]);
                    int st = 0;
                    if (pp > 0) waitpid(pp, &st, 0);
                }
                logmsg("aetherd: net-save mode=%s by uid %d", f[0], puid);
                snprintf(out, sizeof(out), "ok net applied\n%.1200s", cap);
            } else snprintf(out, sizeof(out), "error: cannot write /etc/aether/net.conf\n");
        } else snprintf(out, sizeof(out), "error: usage: net-save mode|ip|netmask|gateway|dns|ssid|psk\n");
    } else if (strcmp(buf, "net-apply") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        pid_t pp = fork();
        if (pp == 0) {
            execl("/bin/sh", "sh", "/etc/aether/net-start.sh", (char *)NULL);
            _exit(127);
        }
        int st = 0;
        if (pp > 0) waitpid(pp, &st, 0);
        snprintf(out, sizeof(out), "%s\n", (pp > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0) ? "ok net applied" : "error: net-start failed");
    } else if (strcmp(buf, "repo-update") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char cap[2600] = "";
        char *av[2] = { "update", NULL };
        int r = run_aet_capture(av, cap, sizeof(cap));
        snprintf(out, sizeof(out), "%s %s\n%.2300s", r == 0 ? "ok" : "error", r == 0 ? "updated" : "update failed", cap);
    } else if (strncmp(buf, "uid-alloc ", 10) == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char key[128] = "";
        if (sscanf(buf + 10, "%127s", key) == 1 && pkgkey_ok(key)) {
            int u = aetherd_uid_alloc(key);
            if (u) snprintf(out, sizeof(out), "ok %d\n", u);
            else snprintf(out, sizeof(out), "error: app UID pool exhausted\n");
        } else snprintf(out, sizeof(out), "usage: uid-alloc <pkg|shared:name>\n");
    } else if (strncmp(buf, "install ", 8) == 0) {
        /* install <absolute path> -- desktop user only; runs `aet install <path>` as root */
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char path[300] = "", rp[4096];
        const char *okpfx[] = { "/tmp/", "/var/tmp/", "/home/aether/", "/media/", "/run/media/", "/mnt/", NULL };
        int path_ok = 0;
        if (sscanf(buf + 8, "%299s", path) == 1 && path[0] == '/' && !strstr(path, "..") &&
            realpath(path, rp) != NULL) {
            struct stat pst;
            for (int i = 0; okpfx[i]; i++)
                if (strncmp(rp, okpfx[i], strlen(okpfx[i])) == 0) { path_ok = 1; break; }
            if (path_ok && (stat(rp, &pst) != 0 || !S_ISREG(pst.st_mode))) path_ok = 0;
        }
        if (path_ok) {
            char cap[2600] = "";
            char *av[3] = { "install", rp, NULL };
            int r = run_aet_capture(av, cap, sizeof(cap));
            logmsg("aetherd: install %s -> %s (uid %d)", rp, r == 0 ? "ok" : "failed", puid);
            snprintf(out, sizeof(out), "%s %s\n%.2300s", r == 0 ? "ok" : "error", r == 0 ? "installed" : "install failed", cap);
        } else snprintf(out, sizeof(out), "error: usage: install <absolute path>\n");
    } else if (strncmp(buf, "clear-data ", 11) == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        char tgt[128] = "";
        if (sscanf(buf + 11, "%127s", tgt) == 1 && pkgkey_ok(tgt)) {
            char dir[300];
            if (strncmp(tgt, "shared:", 7) == 0) snprintf(dir, sizeof(dir), "/home/aether/.apps/shared/%s", tgt + 7);
            else snprintf(dir, sizeof(dir), "/home/aether/.apps/%s", tgt);
            rm_rf_path(dir);
            snprintf(out, sizeof(out), "ok cleared %s\n", tgt);
        } else snprintf(out, sizeof(out), "usage: clear-data <pkg|shared:name>\n");
    } else if (strcmp(buf, "perms-reset") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        int wf = open("/var/lib/aet/permissions.db", O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (wf >= 0) close(wf);
        snprintf(out, sizeof(out), "ok permissions reset\n");
    } else if (strcmp(buf, "clear-cache") == 0) {
        if (!peer_can_admin(puid)) { snprintf(out, sizeof(out), "error: permission denied\n"); goto reply; }
        rm_rf_path("/var/cache/aet/oat");
        mkdir_p("/var/cache/aet/oat", 0755);
        snprintf(out, sizeof(out), "ok cache cleared\n");
    } else {
        snprintf(out, sizeof(out), "commands: status | list | start <svc> | stop <svc> | runlevel <x> | reboot | poweroff | perm-set | apphome | uid-alloc | app-launch | mod-enable | mod-disable | mod-install-sample | sysinstall | install | pkg-install | repo-update | repo-upgrade | ab-status | ab-rollback | net-save | net-saveq | net-apply | uninstall | clear-data | perms-reset | clear-cache\n");
    }
reply:
    if (out[0]) {
        ssize_t r = write(fd, out, strlen(out));
        (void)r;
    }
    close(fd);
}

static void setup_socket(void) {
    unlink(AETHERD_SOCK);
    listen_fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (listen_fd < 0) { logmsg("aetherd: socket failed: %s", strerror(errno)); return; }
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, AETHERD_SOCK, sizeof(a.sun_path) - 1);
    if (bind(listen_fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
        logmsg("aetherd: bind failed: %s", strerror(errno));
        close(listen_fd); listen_fd = -1; return;
    }
    chown(AETHERD_SOCK, 0, 0);
    /* local IPC: any local process may connect, but every command is authenticated
     * with SO_PEERCRED (root or the active login session user may administer). */
    chmod(AETHERD_SOCK, 0666);
    listen(listen_fd, 8);
}

static void reap_children(void) {
    int st;
    pid_t pid;
    while ((pid = waitpid(-1, &st, WNOHANG)) > 0) {
        if (pid == g_desktop_pid) {
            logmsg("aetherd: aurora-desktop (pid %d) exited (status %d)", (int)pid, st);
            g_desktop_pid = 0;
            if (strcmp(g_runlevel, "desktop") == 0) {
                sleep(1);
                start_desktop();
            }
        } else if (pid == g_shell_pid) {
            logmsg("aetherd: shell (pid %d) exited", (int)pid);
            g_shell_pid = 0;
            if (strcmp(g_runlevel, "desktop") != 0) {
                sleep(1);
                start_shell();
            }
        } else {
            for (int i = 0; i < nsvc; i++) {
                if (svcs[i].pid == pid) {
                    svcs[i].pid = 0;
                    time_t now = time(NULL);
                    if (now - svcs[i].last_start < 2) svcs[i].restarts++;
                    else svcs[i].restarts = 0;
                    if (svcs[i].autostart && svcs[i].restarts < 5) {
                        svcs[i].pid = spawn_sh(svcs[i].cmd, "/root", "root");
                        svcs[i].last_start = now;
                    }
                    break;
                }
            }
        }
    }
}

/* ---------------- A/B online update slots ----------------
 * Layout: /var/lib/aet/ab/{active, pending, bootcount, ok, slot_a/root, slot_b/root}
 * aet(1) stages an update tarball into the inactive slot and sets `pending`.
 * On boot we switch to the pending slot, apply its root tree over /, and bump
 * bootcount.  Once userspace is up we mark ok=1 (bootcount=0).  If three boots
 * happen without a successful mark (crash loop), we roll back to the other slot.
 */
static void ab_read(const char *name, char *out, size_t osz) {
    out[0] = 0;
    char p[128];
    snprintf(p, sizeof(p), "/var/lib/aet/ab/%s", name);
    FILE *f = fopen(p, "r");
    if (!f) return;
    if (fgets(out, (int)osz, f)) {
        size_t l = strlen(out);
        while (l > 0 && (out[l-1] == '\n' || out[l-1] == '\r')) out[--l] = 0;
    }
    fclose(f);
}
static void ab_write(const char *name, const char *val) {
    mkdir_p("/var/lib/aet/ab", 0755);
    char p[128];
    snprintf(p, sizeof(p), "/var/lib/aet/ab/%s", name);
    FILE *f = fopen(p, "w");
    if (f) { fprintf(f, "%s\n", val); fclose(f); }
}
static int ab_slot_valid(const char *slot) {
    char p[160];
    snprintf(p, sizeof(p), "/var/lib/aet/ab/slot_%s/root", slot);
    return access(p, R_OK | X_OK) == 0;
}
static void ab_overlay_slot(const char *slot) {
    char cmd[320];
    snprintf(cmd, sizeof(cmd), "cp -a /var/lib/aet/ab/slot_%s/root/. / 2>/dev/null", slot);
    run_sh(cmd);
    logmsg("aetherd: A/B applied slot_%s over /", slot);
}
static void ab_init(void) {
    mkdir_p("/var/lib/aet/ab", 0755);
    char active[8] = "", pending[8] = "", bc[16] = "", ok[8] = "";
    ab_read("active", active, sizeof(active));
    ab_read("pending", pending, sizeof(pending));
    ab_read("bootcount", bc, sizeof(bc));
    ab_read("ok", ok, sizeof(ok));
    if (!active[0]) { ab_write("active", "a"); snprintf(active, sizeof(active), "a"); }
    if (!bc[0]) { ab_write("bootcount", "0"); snprintf(bc, sizeof(bc), "0"); }
    int count = atoi(bc);
    if (pending[0] && strcmp(pending, active) != 0 && ab_slot_valid(pending)) {
        logmsg("aetherd: A/B switching to staged slot_%s", pending);
        ab_overlay_slot(pending);
        ab_write("active", pending);
        snprintf(active, sizeof(active), "%s", pending);
        ab_write("pending", "");
        ab_write("ok", "0");
        ab_write("bootcount", "1");
        return;
    }
    ab_write("pending", "");
    if (strcmp(ok, "1") != 0) {
        count++;
        const char *other = strcmp(active, "a") == 0 ? "b" : "a";
        if (count > 2 && ab_slot_valid(other)) {
            logmsg("aetherd: A/B boot failed %d times -> rolling back to slot_%s", count, other);
            ab_overlay_slot(other);
            ab_write("active", other);
            ab_write("ok", "1");
            ab_write("bootcount", "0");
            return;
        }
        char nb[16]; snprintf(nb, sizeof(nb), "%d", count);
        ab_write("bootcount", nb);
        logmsg("aetherd: A/B active slot_%s not yet confirmed (boot #%d)", active, count);
    }
}
static void ab_mark_ok(void) {
    if (getpid() != 1) return;
    ab_write("ok", "1");
    ab_write("bootcount", "0");
}
/* ---------------- seccomp-BPF + capability bounding-set hardening ----------------
 * Installed right before the main loop: aetherd and every child (desktop, shell,
 * apps, services) inherit the filter. The denylist removes syscalls that no
 * Aether component needs (module loading, ptrace, kexec, clock changes, swap,
 * hostname/domainname changes, syslog, acct, bpf/perf, keyctl, io_uring, ...),
 * so a compromised service cannot load modules or inspect other processes.
 * The capability bounding set drops the matching privileged capabilities so
 * children can never regain them. */
#if defined(__x86_64__)
#define AETHER_AUDIT_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define AETHER_AUDIT_ARCH AUDIT_ARCH_AARCH64
#elif defined(__i386__)
#define AETHER_AUDIT_ARCH AUDIT_ARCH_I386
#endif

static void harden_drop_caps(void) {
    static const int caps[] = {
        CAP_SYS_MODULE, CAP_SYS_PTRACE, CAP_SYS_RAWIO, CAP_SYS_TIME, CAP_SYSLOG,
        CAP_SYS_PACCT, CAP_AUDIT_CONTROL, CAP_MAC_ADMIN,
#ifdef CAP_PERFMON
        CAP_PERFMON,
#endif
#ifdef CAP_BPF
        CAP_BPF,
#endif
    };
    int dropped = 0;
    for (unsigned i = 0; i < sizeof(caps) / sizeof(caps[0]); i++)
        if (prctl(PR_CAPBSET_DROP, caps[i], 0, 0, 0) == 0) dropped++;
    logmsg("harden: capability bounding set narrowed (%d dropped)", dropped);
}

static int harden_seccomp(void) {
#ifdef AETHER_AUDIT_ARCH
    static const int deny[] = {
#ifdef __NR_ptrace
        __NR_ptrace,
#endif
#ifdef __NR_process_vm_readv
        __NR_process_vm_readv,
#endif
#ifdef __NR_process_vm_writev
        __NR_process_vm_writev,
#endif
#ifdef __NR_kexec_load
        __NR_kexec_load,
#endif
#ifdef __NR_kexec_file_load
        __NR_kexec_file_load,
#endif
#ifdef __NR_init_module
        __NR_init_module,
#endif
#ifdef __NR_finit_module
        __NR_finit_module,
#endif
#ifdef __NR_delete_module
        __NR_delete_module,
#endif
#ifdef __NR_create_module
        __NR_create_module,
#endif
#ifdef __NR_syslog
        __NR_syslog,
#endif
#ifdef __NR_acct
        __NR_acct,
#endif
#ifdef __NR_settimeofday
        __NR_settimeofday,
#endif
#ifdef __NR_clock_settime
        __NR_clock_settime,
#endif
#ifdef __NR_clock_adjtime
        __NR_clock_adjtime,
#endif
#ifdef __NR_adjtimex
        __NR_adjtimex,
#endif
#ifdef __NR_swapon
        __NR_swapon,
#endif
#ifdef __NR_swapoff
        __NR_swapoff,
#endif
#ifdef __NR_setdomainname
        __NR_setdomainname,
#endif
#ifdef __NR_sethostname
        __NR_sethostname,
#endif
#ifdef __NR_uselib
        __NR_uselib,
#endif
#ifdef __NR_userfaultfd
        __NR_userfaultfd,
#endif
#ifdef __NR_bpf
        __NR_bpf,
#endif
#ifdef __NR_perf_event_open
        __NR_perf_event_open,
#endif
#ifdef __NR_keyctl
        __NR_keyctl,
#endif
#ifdef __NR_add_key
        __NR_add_key,
#endif
#ifdef __NR_request_key
        __NR_request_key,
#endif
#ifdef __NR_open_by_handle_at
        __NR_open_by_handle_at,
#endif
#ifdef __NR_io_uring_setup
        __NR_io_uring_setup,
#endif
#ifdef __NR_io_uring_enter
        __NR_io_uring_enter,
#endif
#ifdef __NR_io_uring_register
        __NR_io_uring_register,
#endif
    };
    struct sock_filter f[128];
    int n = 0;
    const int nd = (int)(sizeof(deny) / sizeof(deny[0]));
    if (4 + nd * 2 + 1 > (int)(sizeof(f) / sizeof(f[0]))) return -1;
    /* non-native ABI (e.g. 32-bit compat) is refused outright: syscall numbers
     * of the compat table would bypass the denylist below */
    f[n++] = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (unsigned)offsetof(struct seccomp_data, arch));
    f[n++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AETHER_AUDIT_ARCH, 1, 0);
    f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA));
    f[n++] = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, (unsigned)offsetof(struct seccomp_data, nr));
    for (int i = 0; i < nd; i++) {
        f[n++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)deny[i], 0, 1);
        f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (EPERM & SECCOMP_RET_DATA));
    }
    f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    struct sock_fprog prog;
    prog.len = (unsigned short)n;
    prog.filter = f;
    if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) {
        logmsg("harden: seccomp filter not installed: %s", strerror(errno));
        return -1;
    }
    return nd;
#else
    return -1;
#endif
}
static void harden_process(void) {
    harden_drop_caps();
    int nd = harden_seccomp();
    if (nd > 0) logmsg("harden: seccomp-BPF active (%d syscalls denied)", nd);
}

int main(int argc, char **argv) {
    if (argc > 1 && (strcmp(argv[1], "--version") == 0 || strcmp(argv[1], "-v") == 0)) {
        printf("aetherd " AETHERD_VERSION " (Aether Linux init)\n");
        return 0;
    }
    if (argc > 1 && strcmp(argv[1], "--harden-test") == 0) {
        int nd = harden_seccomp();
        if (nd <= 0) { printf("harden-test: seccomp unavailable (%s)\n", strerror(errno)); return 1; }
        errno = 0;
        long pr = syscall(SYS_ptrace, 0 /* PTRACE_TRACEME */, 0, 0, 0);
        int pr_err = errno;
        long pid = syscall(SYS_getpid);
        printf("harden-test: denied=%d ptrace_rc=%ld ptrace_errno=%d getpid=%ld\n", nd, pr, pr_err, pid);
        return (pr == -1 && pr_err == EPERM && pid > 0) ? 0 : 2;
    }
    int is_pid1 = (getpid() == 1);
    signal(SIGCHLD, on_chld);
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    signal(SIGPIPE, SIG_IGN);

    if (is_pid1) {
        setup_mounts();
        sethostname("aether", 6);
        /* device hotplug helper + initial device scan */
        int fd = open("/proc/sys/kernel/hotplug", O_WRONLY);
        if (fd >= 0) { ssize_t r = write(fd, "/sbin/mdev", 10); (void)r; close(fd); }
        if (fork() == 0) {
            int dn = open("/dev/null", O_WRONLY);
            if (dn >= 0) { dup2(dn, 1); dup2(dn, 2); }
            execl("/sbin/mdev", "mdev", "-s", (char *)NULL);
            _exit(0);
        }
        waitpid(-1, NULL, 0);
        logmsg("aetherd: Aether Linux 2.8.0 'Vega' booting (kernel init)");
    }
    if (is_pid1) { setup_persist(); selinux_init(); setup_system_ro(); setup_home_perms(); grant_display_access(); ab_init(); bl_init(); run_modules(); start_network(); }

    detect_runlevel();
    logmsg("aetherd: runlevel=%s", g_runlevel);
    if (is_pid1) write_motd();
    setup_socket();
    harden_process();   /* inherited by services, desktop, shell and sandbox apps */
    if (is_pid1) {
        for (int i = 0; i < nsvc; i++) svcs[i].autostart = 1;
        start_services();
        start_runlevel();
        ab_mark_ok();
    }

    while (!g_stop) {
        struct pollfd p;
        p.fd = listen_fd; p.events = POLLIN; p.revents = 0;
        int r = poll(listen_fd >= 0 ? &p : NULL, listen_fd >= 0 ? 1 : 0, 200);
        if (r > 0 && (p.revents & POLLIN)) {
            int cfd = accept(listen_fd, NULL, NULL);
            if (cfd >= 0) handle_client(cfd);
        }
        if (g_sigchld) { g_sigchld = 0; reap_children(); }
    }
    logmsg("aetherd: shutdown requested");
    kill_pid(&g_desktop_pid, SIGTERM);
    kill_pid(&g_shell_pid, SIGTERM);
    sync();
    if (is_pid1) reboot(RB_POWER_OFF);
    return 0;
}
