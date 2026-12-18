/* aurora-term — Aurora Desktop built-in terminal */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../common/ui.h"

#define MAXLINES 200
#define LINELEN 120
static char lines[MAXLINES][LINELEN];
static int nlines = 0;
static char input[200];
static int inlen = 0;
static Ui ui;

static void add_line(const char *s) {
    if (nlines >= MAXLINES) {
        memmove(lines[0], lines[1], sizeof(lines[0]) * (MAXLINES - 1));
        nlines = MAXLINES - 1;
    }
    snprintf(lines[nlines], LINELEN, "%.119s", s);
    nlines++;
}
static void run_cmd_output(const char *cmd) {
    char full[512];
    snprintf(full, sizeof(full), "%s 2>&1", cmd);
    FILE *p = popen(full, "r");
    if (!p) { add_line("error: popen failed"); return; }
    char buf[256];
    int cnt = 0;
    while (fgets(buf, sizeof(buf), p)) {
        size_t l = strlen(buf);
        while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = 0;
        add_line(buf);
        if (++cnt > 60) break;
    }
    pclose(p);
}
static void exec_line(const char *raw) {
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "%s", raw);
    char *s = cmd;
    while (*s == ' ') s++;
    char prompt[320];
    snprintf(prompt, sizeof(prompt), "aether@aurora:~$ %s", s);
    add_line(prompt);
    if (!*s) return;
    if (strcmp(s, "help") == 0) {
        add_line("Aurora Terminal built-in commands:");
        add_line("  help clear ls pwd cd echo uname whoami date");
        add_line("  aet list | aet search | aet repo | aet version");
        add_line("  reboot | poweroff | exit");
        add_line("Any other command runs via /bin/sh -c");
    } else if (strcmp(s, "clear") == 0) {
        nlines = 0;
    } else if (strcmp(s, "pwd") == 0) {
        char cwd[256];
        add_line(getcwd(cwd, sizeof(cwd)) ? cwd : "/");
    } else if (strcmp(s, "uname") == 0) {
        run_cmd_output("uname -a");
    } else if (strcmp(s, "whoami") == 0) {
        add_line(getenv("USER") ? getenv("USER") : "aether");
    } else if (strcmp(s, "exit") == 0) {
        ui_close(&ui);
        exit(0);
    } else if (strcmp(s, "reboot") == 0) {
        add_line("requesting reboot...");
        int r = system("aetherctl reboot >/dev/null 2>&1"); (void)r;
    } else if (strcmp(s, "poweroff") == 0) {
        add_line("powering off...");
        int r = system("aetherctl poweroff >/dev/null 2>&1"); (void)r;
    } else {
        run_cmd_output(s);
    }
}

static void render(void) {
    ui_clear(&ui, 0x0a0f24);
    ui_fill(&ui, 0, 0, ui.w, 22, 0x141b3a);
    ui_text(&ui, 8, 3, UI_CYAN, "Aurora Terminal");
    int rows = (ui.h - 22 - 20) / 16;
    int start = nlines - rows + 1;
    if (start < 0) start = 0;
    int y = 26;
    for (int i = start; i < nlines; i++, y += 16) {
        unsigned int c = UI_TEXT;
        if (strncmp(lines[i], "aether@aurora", 13) == 0) c = UI_CYAN;
        ui_text(&ui, 8, y, c, lines[i]);
    }
    int py = ui.h - 16;
    ui_text(&ui, 8, py, UI_GREEN, "aether@aurora:~$");
    ui_text(&ui, 8 + 17 * 8, py, UI_TEXT, input);
    int cx = 8 + 17 * 8 + inlen * 8;
    ui_fill(&ui, cx, py, 7, 14, UI_CYAN);
    ui_present(&ui);
}

int main(void) {
    if (ui_open(&ui, "Terminal", 660, 400) < 0) {
        fprintf(stderr, "aurora-term: cannot connect to Aurora desktop\n");
        return 1;
    }
    add_line("Aether Linux 0.2.0 'Aurora' - Aurora Terminal");
    add_line("Type 'help' for built-in commands.");
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 100)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type != AGP_EV_KEY) continue;
        int ch = ev.v[0];
        if (ch == AGP_KEY_ENTER) {
            input[inlen] = 0;
            exec_line(input);
            inlen = 0; input[0] = 0;
        } else if (ch == AGP_KEY_BACKSPACE) {
            if (inlen > 0) input[--inlen] = 0;
        } else if (ch >= 32 && ch < 127 && inlen < (int)sizeof(input) - 2) {
            input[inlen++] = (char)ch;
            input[inlen] = 0;
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
