p='/sandbox/workspace/aether/system/aurora/aurora-settings.c'
s=open(p).read()

s=s.replace('#define PAGE_ABOUT   5\n','#define PAGE_ABOUT   5\n#define PAGE_NETWORK 6\n',1)
old='''static const char *home_titles[] = { "Display", "Appearance", "Navigation", "System Update", "About" };
static const char *home_subs[]   = { "Brightness & screen", "Wallpaper & accent colour", "Phone navigation: buttons / gestures",
                                      "Check and install updates in one tap", "Version & system information" };
#define NUM_HOME 5'''
new='''static const char *home_titles[] = { "Display", "Appearance", "Navigation", "System Update", "About", "Network" };
static const char *home_subs[]   = { "Brightness, volume & screen", "Wallpaper & accent colour", "Phone navigation: buttons / gestures",
                                      "Check and install updates in one tap", "Version & system information", "Ethernet status & DHCP" };
#define NUM_HOME 6'''
assert old in s; s=s.replace(old,new,1)

old='''    (void)H;
    draw_status();
}

static int swatch_rect'''
new='''    /* volume row (0..15) - stored in desktop.conf */
    int vy = py + 36 + 18;
    int vol = conf_get_int("volume", 10);
    if (vol < 0) vol = 0;
    if (vol > 15) vol = 15;
    snprintf(t, sizeof(t), "Volume: %d/15", vol);
    ui_text(&ui, 16, vy, UI_TEXT, t);
    ui_fill(&ui, 16, vy + 18, W - 32, 14, 0x1b2450);
    ui_fill(&ui, 16, vy + 18, (W - 32) * vol / 15, 14, UI_ACCENT);
    ui_fill(&ui, 16, vy + 38, 72, 30, 0x22305f);
    ui_text(&ui, 46, vy + 45, UI_TEXT, "-");
    ui_fill(&ui, 96, vy + 38, 72, 30, 0x22305f);
    ui_text(&ui, 126, vy + 45, UI_TEXT, "+");
    (void)H;
    draw_status();
}

static int swatch_rect'''
assert old in s; s=s.replace(old,new,1)

old='''static void click_display(int x, int y) {
    int W = ui.w;
    int tx = 16, tw = W - 32, ty = 76, th = 20;'''
new='''static void set_volume(int v) {
    if (v < 0) v = 0;
    if (v > 15) v = 15;
    char buf[8];
    snprintf(buf, sizeof(buf), "%d", v);
    conf_set("volume", buf);
    snprintf(status, sizeof(status), "Volume %d/15", v);
    status_kind = 1;
}
static void click_display(int x, int y) {
    int W = ui.w;
    int tx = 16, tw = W - 32, ty = 76, th = 20;
    {   /* volume buttons */
        int by = ty + th + 34, bh = 44;
        int py = by + bh + 18;
        int vy = py + 36 + 18;
        if (y >= vy + 36 && y < vy + 72) {
            if (x >= 16 && x < 88) { set_volume(conf_get_int("volume", 10) - 1); return; }
            if (x >= 96 && x < 168) { set_volume(conf_get_int("volume", 10) + 1); return; }
        }
    }'''
assert old in s; s=s.replace(old,new,1)

old='''static void click_update(int x, int y) {'''
new='''static int net_read_first(const char *path, char *out, size_t osz) {
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[256];
    if (fgets(line, sizeof(line), f)) {
        char *nl = strchr(line, '\\n'); if (nl) *nl = 0;
        snprintf(out, osz, "%s", line);
    }
    fclose(f);
    return out[0] != 0;
}
static void net_info(char *ifname, size_t nsz, char *state, size_t ssz, char *gw, size_t gsz) {
    snprintf(ifname, nsz, "none"); snprintf(state, ssz, "down"); snprintf(gw, gsz, "-");
    DIR *d = opendir("/sys/class/net");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d))) {
            if (strcmp(de->d_name, "lo") == 0 || de->d_name[0] == '.') continue;
            snprintf(ifname, nsz, "%s", de->d_name);
            char p[128], op[32];
            snprintf(p, sizeof(p), "/sys/class/net/%s/operstate", de->d_name);
            if (net_read_first(p, op, sizeof(op))) snprintf(state, ssz, "%s", op);
            break;
        }
        closedir(d);
    }
    FILE *f = fopen("/proc/net/route", "r");
    if (f) {
        char line[256];
        if (fgets(line, sizeof(line), f)) {
            while (fgets(line, sizeof(line), f)) {
                char ifn[32]; unsigned dest = 0, g = 0; int fl = 0;
                if (sscanf(line, "%31s %x %x %*x %*d %*d %*d %*x %d", ifn, &dest, &g, &fl) >= 3 && dest == 0 && g) {
                    unsigned char b0 = (unsigned char)(g & 255), b1 = (unsigned char)((g >> 8) & 255), b2 = (unsigned char)((g >> 16) & 255), b3 = (unsigned char)((g >> 24) & 255);
                    snprintf(gw, gsz, "%u.%u.%u.%u", b0, b1, b2, b3);
                    break;
                }
            }
        }
        fclose(f);
    }
}
static void render_network(void) {
    int W = ui.w;
    draw_header("Network");
    char ifn[32], st[32], gw[32];
    net_info(ifn, sizeof(ifn), st, sizeof(st), gw, sizeof(gw));
    char t[128];
    snprintf(t, sizeof(t), "Interface: %s", ifn);
    ui_text(&ui, 16, 48, UI_TEXT, t);
    snprintf(t, sizeof(t), "Link state: %s", st);
    ui_text(&ui, 16, 72, strcmp(st, "up") == 0 ? UI_GREEN : UI_MUTED, t);
    snprintf(t, sizeof(t), "Default gateway: %s", gw);
    ui_text(&ui, 16, 96, UI_TEXT, t);
    ui_text(&ui, 16, 124, UI_MUTED, "IP address is assigned by DHCP (udhcpc) at boot.");
    ui_fill(&ui, 16, 152, 220, 40, UI_ACCENT);
    ui_text(&ui, 30, 164, 0xffffff, "Renew DHCP lease");
    (void)W;
    draw_status();
}
static void click_network(int x, int y) {
    if (y >= 152 && y < 192 && x >= 16 && x < 236) {
        start_cmd(3, "sh /etc/aether/net-start.sh", "Renewing DHCP lease ...");
    }
}
static void click_update(int x, int y) {'''
assert old in s; s=s.replace(old,new,1)

s=s.replace('#include <time.h>\n#include "../common/ui.h"','#include <time.h>\n#include <dirent.h>\n#include "../common/ui.h"',1)
old='''    case PAGE_ABOUT:   render_about(); break;
    }'''
new='''    case PAGE_ABOUT:   render_about(); break;
    case PAGE_NETWORK: render_network(); break;
    }'''
assert old in s; s=s.replace(old,new,1)
old='''    case PAGE_UPDATE:  click_update(x, y); break;
    default: break;'''
new='''    case PAGE_UPDATE:  click_update(x, y); break;
    case PAGE_NETWORK: click_network(x, y); break;
    default: break;'''
assert old in s; s=s.replace(old,new,1)
open(p,'w').write(s)
print('settings ok')
