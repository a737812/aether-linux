/* Offline test for Aurora Browser's CSS / inline style / image / JS pipeline. */
#define main browser_main
#include "../../system/aurora/aurora-browser.c"
#undef main
int main(int argc, char **argv) {
    const char *img = argc > 1 ? argv[1] : "/tmp/browser_test.png";
    char html[4096];
    snprintf(html, sizeof(html),
        "<html><head><title>T</title><style>"
        "body{background:#101820;color:#e0e0e0;text-align:center;}"
        "h1{color:#ff6600;background-color:#202020;}"
        "p{color:red;} a{color:lime;}"
        "</style></head><body>"
        "<h1>Hello Title</h1><p style=\"color:blue;text-align:right;\">styled para</p>"
        "<div>plain <span style=\"color:#00ffff\">cyan span</span> end</div>"
        "<img alt=\"pic\" src=\"file://%s\">"
        "<a href=\"http://example.com/x\">link text</a>"
        "<script>var x=3; function f(n){return n*2;} document.write('JS='+f(x*7)); alert('hi');</script>"
        "</body></html>", img);
    cur_url[0] = 0; snprintf(cur_url, sizeof(cur_url), "file:///tmp/page.html");
    parse_html(html, strlen(html));
    int css_ok = 0, img_ok = 0, js_ok = 0, inline_ok = 0, align_ok = 0;
    for (int i = 0; i < nlines; i++) {
        VLine *l = &lines[i];
        if (!strcmp(l->text, "Hello Title") && l->has_fg && l->fg == 0xff6600 && l->has_bg) css_ok = 1;
        if (!strcmp(l->text, "styled para") && l->has_fg && l->fg == 0x0000ff && l->align == 2) inline_ok = 1;
        if (!strcmp(l->text, "cyan span") && l->has_fg && l->fg == 0x00ffff) align_ok = 1;
        if (l->img && l->ncells > 0) img_ok = 1;
        if (strstr(l->text, "JS=42")) js_ok = 1;
    }
    printf("css=%d inline=%d span=%d img=%d js=%d status=%s\n", css_ok, inline_ok, align_ok, img_ok, js_ok, status);
    if (!(css_ok && inline_ok && align_ok && img_ok && js_ok)) return 1;
    if (!strstr(status, "hi")) return 1;
    return 0;
}
