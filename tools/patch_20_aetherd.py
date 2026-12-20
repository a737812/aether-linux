import os
os.chdir('/sandbox/workspace/aether/system')

p='init/aetherd.c'; s=open(p).read()

old='''    bind_persist("/etc/aether");
    bind_persist("/var/lib/aet");
    bind_persist("/var/cache/aet");
    bind_persist("/home");
    bind_persist("/usr/share/applications");
    bind_persist("/usr/share/aether/apps");
    bind_persist("/opt");
    logmsg("aetherd: persistent storage on %s mounted at /data (%s)", dev, fresh ? "fresh" : "existing");
    sync();
}'''
new='''    /* 2.0: whole-root overlay persistence. /data/ovl/lower keeps a copy of the image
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
}'''
assert old in s; s=s.replace(old,new,1)

old='''        run_sh("rm -rf /data/home/* /data/var/lib/aet/* /data/var/cache/aet/* 2>/dev/null");'''
new='''        run_sh("rm -rf /data/home/* /data/var/lib/aet/* /data/var/cache/aet/* /data/ovl/upper/home/* /data/ovl/upper/var/lib/aet/* /data/ovl/upper/var/cache/aet/* 2>/dev/null");'''
assert old in s; s=s.replace(old,new,1)

old='''        execl("/usr/bin/aurora-desktop", "aurora-desktop", (char *)NULL);
        execl("/bin/sh", "sh", "-c", "echo 'aetherd: aurora-desktop not found'; exec sh", (char *)NULL);'''
new='''        if (!boot_has("aether.nologin=1") && access("/usr/bin/aurora-login", X_OK) == 0)
            execl("/usr/bin/aurora-login", "aurora-login", (char *)NULL);
        execl("/usr/bin/aurora-desktop", "aurora-desktop", (char *)NULL);
        execl("/bin/sh", "sh", "-c", "echo 'aetherd: aurora-desktop not found'; exec sh", (char *)NULL);'''
assert old in s; s=s.replace(old,new,1)

old='''static void setup_home_perms(void) {
    mkdir_p("/home/aether", 0755);'''
new='''static void setup_home_perms(void) {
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
    mkdir_p("/home/aether", 0755);'''
assert old in s; s=s.replace(old,new,1)
open(p,'w').write(s)
print('aetherd ok')

p='Makefile'; s=open(p).read()
s=s.replace('APPS := aurora-term aurora-files aurora-store aurora-settings aurora-edit aurora-calc aurora-about aurora-installer aurora-bl aurora-root aurora-browser',
            'APPS := aurora-term aurora-files aurora-store aurora-settings aurora-edit aurora-calc aurora-about aurora-installer aurora-bl aurora-root aurora-browser aurora-login aurora-logs')
anchor='''$(BIN)/aurora-browser: aurora/aurora-browser.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
\t$(CC) $(CFLAGS) -o $@ aurora/aurora-browser.c $(COMMON_UI)
'''
add=anchor+'''$(BIN)/aurora-login: aurora/aurora-login.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
\t$(CC) $(CFLAGS) -o $@ aurora/aurora-login.c $(COMMON_UI)
$(BIN)/aurora-logs: aurora/aurora-logs.c $(COMMON_UI) common/ui.h common/agp.h | $(BIN)
\t$(CC) $(CFLAGS) -o $@ aurora/aurora-logs.c $(COMMON_UI)
'''
assert anchor in s; s=s.replace(anchor,add,1)
open(p,'w').write(s)
print('makefile ok')
