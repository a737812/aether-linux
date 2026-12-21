/* Offline test for v2.6.1 browser additions:
 *   - JS objects / arrays / for..in / string+array methods / new+this
 *   - minimal DOM: getElementById + textContent/innerHTML re-render
 *   - CSS display:flex and display:grid (text-column approximation)
 *   - JPEG image decoding through aurora-img.h/aurora-jpeg.h
 */
#define main browser_main
#include "../../system/aurora/aurora-browser.c"
#undef main

static int has_substr(const char *s, const char *sub) { return strstr(s, sub) != NULL; }
static int line_eq(int i, const char *s) { return i >= 0 && i < nlines && strcmp(lines[i].text, s) == 0; }

int main(int argc, char **argv) {
    const char *jpg = argc > 1 ? argv[1] : "tools/tests/jpeg_rgb420.jpg";
    char html[8192];
    snprintf(html, sizeof(html),
        "<html><head><title>V26</title><style>"
        "body{background:#101820;color:#e0e0e0;}"
        ".row{display:flex;}"
        ".col{display:flex;flex-direction:column;}"
        ".grid{display:grid;grid-template-columns:repeat(2,1fr);}"
        "</style></head><body>"
        "<div id=\"box\">initial text</div>"
        "<div id=\"htmlbox\"><b>bold</b> inner</div>"
        "<div class=\"row\"><div>A1<br>A2</div><div>B1</div></div>"
        "<div class=\"col\"><div>C1</div><div>C2</div></div>"
        "<div class=\"grid\"><div>G1</div><div>G2</div><div>G3</div><div>G4</div></div>"
        "<img alt=\"pic\" src=\"file://%s\">"
        "<script>"
        "var arr=[3,1,2]; arr.push(4); var joined=arr.join('+');"
        "var o={name:'aether',n:2};"
        "document.getElementById('box').textContent='changed:'+joined+' '+o.name;"
        "var out=''; for (var k in o) out+=k+'='+o[k]+';';"
        "document.write(out);"
        "function Pt(x,y){ this.x=x; this.y=y; }"
        "var p=new Pt(3,4); document.write('pt='+(p.x+p.y));"
        "document.getElementById('htmlbox').innerHTML='<i>re</i>placed <b>x</b>';"
        "</script>"
        "</body></html>", jpg);

    cur_url[0] = 0;
    snprintf(cur_url, sizeof(cur_url), "file:///tmp/page.html");
    parse_html(html, strlen(html));

    int ok_dom = 0, ok_forin = 0, ok_new = 0, ok_html = 0;
    int ok_flex = 0, ok_flexcol = 0, ok_grid = 0, ok_img = 0, ok_domread = 0;
    for (int i = 0; i < nlines; i++) {
        VLine *l = &lines[i];
        if (strcmp(l->text, "changed:3+1+2+4 aether") == 0) ok_dom = 1;
        if (strstr(l->text, "name=aether;n=2;")) ok_forin = 1;
        if (strstr(l->text, "pt=7")) ok_new = 1;
        if (strstr(l->text, "replaced x")) ok_html = 1;
        if (strstr(l->text, "A1") && strstr(l->text, "B1")) ok_flex = 1;
        if (strstr(l->text, "G1") && strstr(l->text, "G2")) ok_grid = 1;
        if (l->img && l->ncells > 0) ok_img = 1;
        if (strstr(l->text, "C1")) {
            for (int j2 = i + 1; j2 < nlines && j2 <= i + 2; j2++) if (strstr(lines[j2].text, "C2")) ok_flexcol = 1;
        }
    }
    /* textContent read-back: a script that copies box text into another element */
    {
        char h2[1024];
        snprintf(h2, sizeof(h2),
            "<html><body><div id=\"src\">hello dom</div><div id=\"dst\">x</div>"
            "<script>var s=document.getElementById('src').textContent;"
            "document.getElementById('dst').textContent='copy:'+s;</script></body></html>");
        cur_url[0] = 0;
        parse_html(h2, strlen(h2));
        for (int i = 0; i < nlines; i++) if (strstr(lines[i].text, "copy:hello dom")) ok_domread = 1;
    }

    printf("dom=%d domread=%d forin=%d new=%d html=%d flex=%d flexcol=%d grid=%d img=%d\n",
           ok_dom, ok_domread, ok_forin, ok_new, ok_html, ok_flex, ok_flexcol, ok_grid, ok_img);
    int bad = !(ok_dom && ok_domread && ok_forin && ok_new && ok_html && ok_flex && ok_flexcol && ok_grid && ok_img);
    if (bad) {
        printf("---- lines ----\n");
        for (int i = 0; i < nlines && i < 60; i++) printf("%2d |%s|\n", i, lines[i].text);
        return 1;
    }
    return 0;
}
