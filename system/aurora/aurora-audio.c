/* aurora-audio — hardware audio output for Aether Linux using raw ALSA ioctls
 * (no libasound dependency).  Plays a sine test tone on the first PCM playback
 * device (/dev/snd/pcmC*D*p) scaled by the Settings volume (desktop.conf 0..15).
 *
 * Usage:
 *   aurora-audio list               list /dev/snd playback/capture PCM devices
 *   aurora-audio beep [freq] [ms]   play a tone (default 440 Hz, 300 ms)
 *   aurora-audio info               print selected device info
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <math.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sound/asound.h>

#ifndef SNDRV_PCM_HW_PARAM_FIRST_INTERVAL
#define SNDRV_PCM_HW_PARAM_FIRST_INTERVAL SNDRV_PCM_HW_PARAM_SAMPLE_BITS
#endif

static int conf_get_int(const char *key, int def) {
    const char *p = getenv("AETHER_DESKTOP_CONF");
    if (!p || !*p) p = "/etc/aether/desktop.conf";
    FILE *f = fopen(p, "r");
    if (!f) return def;
    char line[200]; int v = def;
    size_t kl = strlen(key);
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, key, kl) == 0 && line[kl] == '=') v = atoi(line + kl + 1);
    }
    fclose(f);
    return v;
}

static int find_playback(char *out, size_t osz) {
    const char *env = getenv("AETHER_AUDIO_DEV");
    if (env && access(env, R_OK | W_OK) == 0) { snprintf(out, osz, "%s", env); return 0; }
    DIR *d = opendir("/dev/snd");
    if (!d) return -1;
    struct dirent *de;
    char best[128] = "";
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, "pcmC", 4) == 0 && strchr(de->d_name, 'p')) {
            char path[160];
            snprintf(path, sizeof(path), "/dev/snd/%s", de->d_name);
            if (access(path, R_OK | W_OK) == 0) {
                /* prefer subdevice 0 */
                if (best[0] == 0 || strstr(path, "D0p") || !strstr(best, "D0p")) {
                    if (best[0] == 0) snprintf(best, sizeof(best), "%s", path);
                    else if (strstr(path, "D0p")) snprintf(best, sizeof(best), "%s", path);
                }
            }
        }
    }
    closedir(d);
    if (!best[0]) return -1;
    snprintf(out, osz, "%s", best);
    return 0;
}

static int cmd_list(void) {
    DIR *d = opendir("/dev/snd");
    if (!d) { printf("aurora-audio: /dev/snd not present (no ALSA driver loaded)\n"); return 1; }
    struct dirent *de; int found = 0;
    while ((de = readdir(d))) {
        if (strncmp(de->d_name, "pcmC", 4) != 0) continue;
        char path[160];
        snprintf(path, sizeof(path), "/dev/snd/%s", de->d_name);
        int fd = open(path, O_RDWR);
        if (fd < 0) fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        struct snd_pcm_info info; memset(&info, 0, sizeof(info));
        if (ioctl(fd, SNDRV_PCM_IOCTL_INFO, &info) == 0) {
            printf("%s  card=%u dev=%u sub=%u  %s / %s  %s\n", de->d_name,
                   info.card, info.device, info.subdevice, info.id, info.name,
                   (info.stream == SNDRV_PCM_STREAM_PLAYBACK) ? "playback" : "capture");
            found = 1;
        }
        close(fd);
    }
    closedir(d);
    if (!found) printf("aurora-audio: no accessible PCM devices\n");
    return found ? 0 : 1;
}

static int cmd_beep(int freq, int ms) {
    char dev[128];
    if (find_playback(dev, sizeof(dev)) != 0) {
        fprintf(stderr, "aurora-audio: no playback device in /dev/snd\n");
        return 1;
    }
    int fd = open(dev, O_RDWR);
    if (fd < 0) { fprintf(stderr, "aurora-audio: open %s: %s\n", dev, strerror(errno)); return 1; }
    struct snd_pcm_info info; memset(&info, 0, sizeof(info));
    if (ioctl(fd, SNDRV_PCM_IOCTL_INFO, &info) == 0)
        fprintf(stderr, "aurora-audio: %s (%s)\n", dev, info.name);
    const int rate = 44100, channels = 2;
    struct snd_pcm_hw_params p; memset(&p, 0, sizeof(p));
    p.flags = SNDRV_PCM_HW_PARAMS_NORESAMPLE;
    for (int i = 0; i < 3; i++) for (int k = 0; k < 8; k++) p.masks[i].bits[k] = 0xffffffffu;
    for (int i = 0; i < 12; i++) { p.intervals[i].min = 0; p.intervals[i].max = 0xffffffffu; p.intervals[i].integer = 0; p.intervals[i].empty = 0; }
    memset(&p.masks[0], 0, sizeof(p.masks[0])); p.masks[0].bits[0] = 1u << SNDRV_PCM_ACCESS_RW_INTERLEAVED;
    memset(&p.masks[1], 0, sizeof(p.masks[1])); p.masks[1].bits[0] = 1u << SNDRV_PCM_FORMAT_S16_LE;
    memset(&p.masks[2], 0, sizeof(p.masks[2])); p.masks[2].bits[0] = 1u << SNDRV_PCM_SUBFORMAT_STD;
#define IV(idx, lo, hi) do { p.intervals[idx].min = (lo); p.intervals[idx].max = (hi); p.intervals[idx].integer = 1; } while (0)
    /* interval indices are relative to FIRST_INTERVAL (SAMPLE_BITS=3):
     * CHANNELS=5 -> 2, RATE=6 -> 3, PERIOD_SIZE=8 -> 5, PERIODS=10 -> 7, BUFFER_SIZE=12 -> 9 */
    IV(SNDRV_PCM_HW_PARAM_CHANNELS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL, channels, channels);
    IV(SNDRV_PCM_HW_PARAM_RATE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL, rate, rate);
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 512;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 4096;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIOD_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIODS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 2;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIODS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 8;
    p.intervals[SNDRV_PCM_HW_PARAM_PERIODS - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].integer = 1;
    p.intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].min = 4096;
    p.intervals[SNDRV_PCM_HW_PARAM_BUFFER_SIZE - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL].max = 32768;
    if (ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &p) < 0) {
        fprintf(stderr, "aurora-audio: HW_PARAMS: %s\n", strerror(errno));
        close(fd); return 1;
    }
    if (ioctl(fd, SNDRV_PCM_IOCTL_PREPARE) < 0) {
        fprintf(stderr, "aurora-audio: PREPARE: %s\n", strerror(errno));
        close(fd); return 1;
    }
    int vol = conf_get_int("volume", 10);
    if (vol < 0) vol = 0; if (vol > 15) vol = 15;
    double amp = 9000.0 * (double)vol / 15.0;
    int total = rate * (ms > 0 ? ms : 300) / 1000;
    if (total < 64) total = 64;
    int fade = rate / 200; /* 5 ms */
    int chunk = 1024;
    short *buf = (short *)malloc(sizeof(short) * (size_t)chunk * channels);
    if (!buf) { close(fd); return 1; }
    int written = 0;
    while (written < total) {
        int n = total - written; if (n > chunk) n = chunk;
        for (int i = 0; i < n; i++) {
            int idx = written + i;
            double env = 1.0;
            if (idx < fade) env = (double)idx / fade;
            else if (idx > total - fade) env = (double)(total - idx) / fade;
            short s = (short)(sin(2.0 * 3.141592653589793 * freq * idx / rate) * amp * env);
            buf[i * 2] = s; buf[i * 2 + 1] = s;
        }
        struct snd_xferi x; x.buf = buf; x.frames = (snd_pcm_uframes_t)n; x.result = 0;
        if (ioctl(fd, SNDRV_PCM_IOCTL_WRITEI_FRAMES, &x) < 0) {
            fprintf(stderr, "aurora-audio: WRITE: %s\n", strerror(errno));
            free(buf); close(fd); return 1;
        }
        if (x.result <= 0) break;
        written += (int)x.result;
    }
    ioctl(fd, SNDRV_PCM_IOCTL_DRAIN);
    free(buf);
    close(fd);
    printf("aurora-audio: played %d Hz for %d ms on %s (volume %d/15)\n", freq, ms, dev, vol);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2 || strcmp(argv[1], "list") == 0) return cmd_list();
    if (strcmp(argv[1], "info") == 0) {
        char dev[128];
        if (find_playback(dev, sizeof(dev)) != 0) { printf("no playback device\n"); return 1; }
        printf("playback device: %s\n", dev);
        return 0;
    }
    if (strcmp(argv[1], "beep") == 0 || strcmp(argv[1], "play") == 0) {
        int freq = argc >= 3 ? atoi(argv[2]) : 440;
        int ms = argc >= 4 ? atoi(argv[3]) : 300;
        if (freq < 40 || freq > 12000) freq = 440;
        if (ms < 20 || ms > 10000) ms = 300;
        return cmd_beep(freq, ms);
    }
    printf("usage: aurora-audio list | info | beep [freq] [ms]\n");
    return 0;
}
