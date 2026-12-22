/* Offline test for v2.8.0 browser additions:
 *   - JS: class/extends/super/static, arrows/function expressions, for..of, switch,
 *     do..while, try/catch/finally, template literals, JSON, Object.*, array callbacks
 *   - DOM: createElement/appendChild/textContent/querySelectorAll/addEventListener/onclick
 *   - timers: setTimeout / setInterval fired by pump_js_timers()
 *   - click() dispatches DOM click events by line hit-testing
 */
#define main browser_main
#include "../../system/aurora/aurora-browser.c"
#undef main

static int has_line(const char *sub) {
    for (int i = 0; i < nlines; i++) if (strstr(lines[i].text, sub)) return i;
    return -1;
}

int main(void) {
    static char html[8192];
    snprintf(html, sizeof(html),
        "<html><head><title>V28</title></head><body>"
        "<div id=\"out\">start</div>"
        "<div id=\"btn\">press me</div>"
        "<div id=\"list\"></div>"
        "<script>"
        "class Animal { constructor(n){ this.n = n; } speak(){ return this.n + ':??'; } static kind(){ return 'animal'; } }"
        "class Dog extends Animal { constructor(n){ super(n); } speak(){ return super.speak() + ' woof'; } }"
        "var d = new Dog('rex'); document.write('dog=' + d.speak() + ' kind=' + Animal.kind() + '\\n');"
        "var arr = [5, 3, 8]; document.write('sorted=' + arr.sort((a,b)=>a-b).join(',') + ' map=' + arr.map(x=>x+1).join(',') + '\\n');"
        "var msg = ''; switch (2) { case 1: msg='a'; break; case 2: msg='b'; break; default: msg='c'; } document.write('sw=' + msg + '\\n');"
        "var k = 0; do { k++; } while (k < 4); document.write('k=' + k + '\\n');"
        "try { throw new Error('bad'); } catch (e) { document.write('err=' + e.message + '\\n'); }"
        "var who = 'aether'; document.write(`tpl=${who}:${2+3}\\n`);"
        "var j = JSON.parse('{\"a\":[1,2],\"b\":7}'); document.write('json=' + j.a[1] + ',' + j.b + ' ' + JSON.stringify({x:1}) + '\\n');"
        "var out = document.getElementById('out');"
        "var btn = document.getElementById('btn');"
        "btn.addEventListener('click', function(e){ out.textContent = 'clicked:' + e.type; });"
        "var ul = document.getElementById('list');"
        "var li = document.createElement('li'); li.textContent = 'dyn-item'; ul.appendChild(li);"
        "var all = document.querySelectorAll('#btn'); document.write('qa=' + all.length + '\\n');"
        "var tid = setTimeout(function(){ out.textContent = 'timer-fired'; }, 10);"
        "var t2 = setTimeout(function(){ document.all; }, 5); clearTimeout(t2);"
        "</script></body></html>");

    cur_url[0] = 0;
    snprintf(cur_url, sizeof(cur_url), "file:///tmp/v28.html");
    parse_html(html, (size_t)strlen(html));

    int fail = 0;
    #define CK(cond, name) do { if (cond) printf("  ok: %s\n", name); else { printf("FAIL: %s\n", name); fail = 1; } } while (0)
    CK(has_line("dog=rex:?? woof kind=animal") >= 0, "class extends super static");
    CK(has_line("sorted=3,5,8 map=4,6,9") >= 0, "arrow callbacks sort/map");
    CK(has_line("sw=b") >= 0, "switch");
    CK(has_line("k=4") >= 0, "do..while");
    CK(has_line("err=bad") >= 0, "try/catch/Error");
    CK(has_line("tpl=aether:5") >= 0, "template literal");
    CK(has_line("json=2,7 {\"x\":1}") >= 0, "JSON parse/stringify");
    CK(has_line("qa=1") >= 0, "querySelectorAll");
    CK(has_line("dyn-item") >= 0, "createElement/appendChild/textContent");

    /* click on the "btn" line dispatches the addEventListener handler */
    ui.w = 760; ui.h = 600;   /* headless: no window opened, click() needs the geometry */
    int bi = has_line("press me");
    CK(bi >= 0, "btn line present");
    if (bi >= 0) {
        click(12, content_y0 + (bi - scroll_y) * 16 + 4);
        CK(has_line("clicked:click") >= 0, "click event -> textContent updated");
    }
    /* setTimeout fires -> textContent updated to timer-fired */
    usleep(30000);
    pump_js_timers();
    CK(has_line("timer-fired") >= 0, "setTimeout fired by pump_js_timers");
    printf(fail ? "BROWSER_V28 TEST FAILED\n" : "BROWSER_V28 TEST PASSED\n");
    return fail;
}
