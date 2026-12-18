/* aurora-calc — Aurora Desktop calculator */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../common/ui.h"

static Ui ui;
static char expr[128] = "";
static char result[128] = "";
static const char *perr = NULL;

/* recursive descent evaluator for + - * / % ( ) and unary - */
static double p_expr(const char **s);
static void skip(const char **s) { while (**s == ' ') (*s)++; }
static double p_primary(const char **s) {
    skip(s);
    if (**s == '(') { (*s)++; double v = p_expr(s); skip(s); if (**s == ')') (*s)++; return v; }
    if (**s == '-') { (*s)++; return -p_primary(s); }
    if (**s == '+') { (*s)++; return p_primary(s); }
    char *end = NULL;
    double v = strtod(*s, &end);
    if (end == *s) { perr = "syntax error"; return 0; }
    *s = end;
    skip(s);
    if (**s == '%') { (*s)++; double r = p_primary(s); return r != 0 ? fmod(v, r) : 0; }
    return v;
}
static double p_term(const char **s) {
    double v = p_primary(s);
    for (;;) {
        skip(s);
        if (**s == '*') { (*s)++; v *= p_primary(s); }
        else if (**s == '/' && (*s)[1] != '/') { (*s)++; double d = p_primary(s); v = d != 0 ? v / d : 0; if (d == 0) perr = "division by zero"; }
        else break;
    }
    return v;
}
static double p_expr(const char **s) {
    double v = p_term(s);
    for (;;) {
        skip(s);
        if (**s == '+') { (*s)++; v += p_term(s); }
        else if (**s == '-') { (*s)++; v -= p_term(s); }
        else break;
    }
    return v;
}
static void render(void) {
    ui_clear(&ui, UI_BG);
    ui_fill(&ui, 0, 0, ui.w, 24, UI_BAR);
    ui_fill(&ui, 0, 24, ui.w, 1, UI_ACCENT);
    ui_text(&ui, 8, 4, UI_CYAN, "Calculator");
    ui_rect(&ui, 10, 40, ui.w - 20, 40, UI_ACCENT);
    ui_text(&ui, 20, 52, UI_TEXT, expr[0] ? expr : "0");
    if (result[0]) ui_text(&ui, 20, 96, UI_GREEN, result);
    const char *help[] = { "Type an expression, e.g. (12+8)*3/5", "Enter: evaluate   ESC: clear   x: close window" };
    for (int i = 0; i < 2; i++) ui_text(&ui, 12, 140 + i * 18, UI_MUTED, help[i]);
    ui_present(&ui);
}
int main(void) {
    if (ui_open(&ui, "Calculator", 420, 240) < 0) return 1;
    render();
    for (;;) {
        agp_event ev;
        if (!ui_poll(&ui, &ev, 150)) continue;
        if (ev.type == AGP_EV_CLOSE) break;
        if (ev.type != AGP_EV_KEY) continue;
        int k = ev.v[0];
        int len = (int)strlen(expr);
        if (k == AGP_KEY_ESC) { expr[0] = 0; result[0] = 0; }
        else if (k == AGP_KEY_BACKSPACE) { if (len > 0) expr[len - 1] = 0; }
        else if (k == AGP_KEY_ENTER || k == '=') {
            if (expr[0]) {
                const char *p = expr;
                perr = NULL;
                double v = p_expr(&p);
                skip(&p);
                if (perr) snprintf(result, sizeof(result), "error: %s", perr);
                else if (*p) snprintf(result, sizeof(result), "error: syntax error");
                else {
                    if (v == (long long)v) snprintf(result, sizeof(result), "= %lld", (long long)v);
                    else snprintf(result, sizeof(result), "= %.6g", v);
                    snprintf(expr, sizeof(expr), "%.6g", v);
                }
            }
        } else if (len < (int)sizeof(expr) - 2 &&
                   ((k >= '0' && k <= '9') || strchr("+-*/().%", k))) {
            expr[len] = (char)k; expr[len + 1] = 0;
        }
        render();
    }
    ui_close(&ui);
    return 0;
}
