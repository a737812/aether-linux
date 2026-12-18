/* aetherctl — control client for aetherd (/run/aetherd.sock) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: aetherctl <status|list|start <svc>|stop <svc>|runlevel <x>|reboot|poweroff>\n");
        return 2;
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
