/* aetherctl — control client for aetherd (/run/aetherd.sock) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "../aet/sha256.h"

static int conf_update(const char *key, const char *val) {
    const char *p = getenv("AETHER_DESKTOP_CONF");
    if (!p || !*p) p = "/etc/aether/desktop.conf";
    char buf[4096];
    size_t bl = 0;
    FILE *f = fopen(p, "r");
    if (f) { bl = fread(buf, 1, sizeof(buf) - 1, f); buf[bl] = 0; fclose(f); } else buf[0] = 0;
    char out[4608];
    size_t ol = 0, kl = strlen(key);
    char *q = buf;
    while (*q) {
        char *nl = strchr(q, '\n');
        size_t ll = nl ? (size_t)(nl - q) : strlen(q);
        int skip = (ll > kl && strncmp(q, key, kl) == 0 && q[kl] == '=');
        if (!skip && ll > 0 && ol + ll + 2 < sizeof(out)) { memcpy(out + ol, q, ll); ol += ll; out[ol++] = '\n'; }
        if (!nl) break;
        q = nl + 1;
    }
    if (val) ol += (size_t)snprintf(out + ol, sizeof(out) - ol, "%s=%s\n", key, val);
    f = fopen(p, "w");
    if (!f) { perror("aetherctl: desktop.conf"); return 1; }
    fwrite(out, 1, ol, f);
    fclose(f);
    return 0;
}
int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: aetherctl <status|list|start <svc>|stop <svc>|runlevel <x>|reboot|poweroff|soft-reboot|bl-status|unlock-bootloader|relock-bootloader|set-lockpass <pw>|clear-lockpass>\n");
        return 2;
    }
    if (strcmp(argv[1], "set-lockpass") == 0) {
        if (argc < 3) { fprintf(stderr, "usage: aetherctl set-lockpass <password>\n"); return 2; }
        char hx[65];
        sha256_hex(argv[2], strlen(argv[2]), hx);
        if (conf_update("lock_pw", hx) != 0) return 1;
        conf_update("lock", "1");
        printf("ok lock password set (sha256 %s) - lock screen will require it on boot\n", hx);
        return 0;
    }
    if (strcmp(argv[1], "clear-lockpass") == 0) {
        if (conf_update("lock_pw", NULL) != 0) return 1;
        printf("ok lock password cleared\n");
        return 0;
    }
    char cmd[512] = "";
    for (int i = 1; i < argc; i++) {
        if (i > 1) strncat(cmd, " ", sizeof(cmd) - strlen(cmd) - 1);
        strncat(cmd, argv[i], sizeof(cmd) - strlen(cmd) - 1);
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return 1; }
    struct sockaddr_un a;
    memset(&a, 0, sizeof(a));
    a.sun_family = AF_UNIX;
    const char *sock = getenv("AETHERD_SOCK");
    if (!sock || !*sock) sock = "/run/aetherd.sock";
    strncpy(a.sun_path, sock, sizeof(a.sun_path) - 1);
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) < 0) {
        fprintf(stderr, "aetherctl: cannot connect to %s (is aetherd running?)\n", sock);
        return 1;
    }
    if (write(fd, cmd, strlen(cmd)) < 0) { perror("write"); close(fd); return 1; }
    char buf[4096];
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0) fwrite(buf, 1, (size_t)n, stdout);
    close(fd);
    return 0;
}
