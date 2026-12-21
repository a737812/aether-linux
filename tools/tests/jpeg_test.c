/* jpeg_test.c — decode one image through aurora-img.h (aimg_load_file) and
 * report dimensions, a pixel checksum and simple statistics.
 *
 * usage: jpeg_test <file> [--raw <out.rgb>]
 *   stdout lines:
 *     <w> <h>
 *     sum <8 hex digits>
 *     mean <r> <g> <b>
 *     range <rmin> <rmax> <gmin> <gmax> <bmin> <bmax>
 *     px <x> <y> <r> <g> <b>      (a few sampled pixels)
 *   exit code 0 on success, 1 when the decoder rejects the file.
 */
#include "../../system/aurora/aurora-img.h"

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <image.jpg> [--raw <out.rgb>]\n", argv[0]);
        return 2;
    }
    const char *rawpath = NULL;
    for (int i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--raw") && i + 1 < argc) rawpath = argv[++i];
    }
    AImg im;
    if (!aimg_load_file(argv[1], &im)) {
        fprintf(stderr, "FAIL decode %s\n", argv[1]);
        return 1;
    }
    size_t total = (size_t)im.w * (size_t)im.h * 3u;
    unsigned int fnv = 2166136261u;
    unsigned long long sum[3] = { 0, 0, 0 };
    int mn[3] = { 255, 255, 255 }, mx[3] = { 0, 0, 0 };
    for (int y = 0; y < im.h; y++) {
        for (int x = 0; x < im.w; x++) {
            const unsigned char *p = im.rgb + ((size_t)y * (size_t)im.w + (size_t)x) * 3u;
            for (int c = 0; c < 3; c++) {
                fnv = (fnv ^ p[c]) * 16777619u;
                sum[c] += p[c];
                if (p[c] < mn[c]) mn[c] = p[c];
                if (p[c] > mx[c]) mx[c] = p[c];
            }
        }
    }
    printf("%d %d\n", im.w, im.h);
    printf("sum %08x\n", fnv);
    size_t npix = (size_t)im.w * (size_t)im.h;
    printf("mean %llu %llu %llu\n",
           (unsigned long long)((sum[0] + npix / 2) / npix),
           (unsigned long long)((sum[1] + npix / 2) / npix),
           (unsigned long long)((sum[2] + npix / 2) / npix));
    printf("range %d %d %d %d %d %d\n", mn[0], mx[0], mn[1], mx[1], mn[2], mx[2]);
    /* a few sampled pixels: the four corners and the centre */
    static const double fx[5] = { 0.0, 1.0, 0.0, 1.0, 0.5 };
    static const double fy[5] = { 0.0, 0.0, 1.0, 1.0, 0.5 };
    for (int i = 0; i < 5; i++) {
        int x = (int)(fx[i] * (im.w - 1) + 0.5), y = (int)(fy[i] * (im.h - 1) + 0.5);
        const unsigned char *p = im.rgb + ((size_t)y * (size_t)im.w + (size_t)x) * 3u;
        printf("px %d %d %d %d %d\n", x, y, p[0], p[1], p[2]);
    }
    if (rawpath) {
        FILE *f = fopen(rawpath, "wb");
        if (!f) { fprintf(stderr, "cannot write %s\n", rawpath); aimg_free(&im); return 2; }
        if (fwrite(im.rgb, 1, total, f) != total) { fclose(f); aimg_free(&im); return 2; }
        fclose(f);
    }
    aimg_free(&im);
    return 0;
}
