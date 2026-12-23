// Changes Discord's colors with the variables of ~/.config/rustcord/quick.css. The client is not a
// web page, so the rest of CSS cannot work, but its themes give colors the same names as the website.
#define _GNU_SOURCE
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rustcord.h"

typedef struct { const char *at; size_t len; } Span;
typedef struct { Span name, value; } Variable;

static size_t parse(char *css, Variable *variables, size_t max) {
    size_t count = 0;
    for (char *start; (start = strstr(css, "/*"));) {
        char *end = strstr(start + 2, "*/");
        memset(start, ' ', end ? (size_t)(end + 2 - start) : strlen(start));
    }
    for (char *p = css; count < max && (p = strstr(p, "--"));) {
        Span name = {p + 2, strspn(p + 2, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")};
        p += 2 + name.len;
        p += strspn(p, " \t\r\n");
        if (*p != ':') continue; // It is used here, not set.
        p += 1 + strspn(p + 1, " \t\r\n");
        variables[count++] = (Variable){name, {p, strcspn(p, ";}")}};
        p += variables[count - 1].value.len;
    }
    return count;
}

// Like in CSS, the last one wins.
static const Variable *get(const Variable *variables, size_t count, Span name) {
    while (count--) if (variables[count].name.len == name.len && !memcmp(variables[count].name.at, name.at, name.len)) return &variables[count];
    return NULL;
}

static int byte(double value) { return value <= 0 ? 0 : value >= 1 ? 255 : (int)lround(value * 255); }

// Reads #hex, rgb(), hsl() and var() into eight hexadecimal digits.
static int color(const Variable *variables, size_t count, Span value, int depth, char out[9]) {
    char text[128];
    if (depth > 8 || value.len >= sizeof text) return 0;
    memcpy(text, value.at, value.len);
    text[value.len] = 0;
    if (*text == '#') {
        const char *hex = text + 1;
        size_t len = strspn(hex, "0123456789abcdefABCDEF");
        if (len == 3 || len == 4) snprintf(out, 9, "%c%c%c%c%c%c%c%c", hex[0], hex[0], hex[1], hex[1], hex[2], hex[2], len == 4 ? hex[3] : 'f', len == 4 ? hex[3] : 'f');
        else if (len == 6 || len == 8) snprintf(out, 9, "%.*s%s", (int)len, hex, len == 6 ? "ff" : "");
        else return 0;
        return 1;
    }
    if (!strncmp(text, "var(--", 6)) {
        size_t len = strcspn(text + 6, " ,)");
        const Variable *other = get(variables, count, (Span){text + 6, len});
        if (other) return color(variables, count, other->value, depth + 1, out);
        const char *other_choice = strchr(text, ',');
        if (!other_choice) return 0;
        other_choice += 1 + strspn(other_choice + 1, " ");
        return color(variables, count, (Span){value.at + (other_choice - text), value.len - (other_choice - text)}, depth + 1, out);
    }
    int hsl = !strncmp(text, "hsl", 3);
    char *p = strchr(text, '(');
    double n[4] = {0, 0, 0, 1};
    if (!p || (!hsl && strncmp(text, "rgb", 3))) return 0;
    p++;
    for (int i = 0; i < 4; i++) {
        p += strspn(p, " ,/\t\r\n");
        char *end;
        double number = strtod(p, &end);
        if (end == p) { if (i == 3) break; return 0; } // Only the opacity can be missing.
        p = end;
        int percent = *p == '%';
        if (percent) p++;
        while (isalpha((unsigned char)*p)) p++; // deg
        n[i] = percent || (hsl && (i == 1 || i == 2)) ? number / 100 : i == 3 ? number : hsl ? number / 360 : number / 255;
    }
    if (hsl) {
        double hue = (n[0] - floor(n[0])) * 12, range = n[1] * fmin(n[2], 1 - n[2]), light = n[2];
        static const double starts[3] = {0, 8, 4};
        for (int i = 0; i < 3; i++) {
            double k = fmod(starts[i] + hue, 12);
            n[i] = light - range * fmax(-1, fmin(fmin(k - 3, 9 - k), 1));
        }
    }
    snprintf(out, 9, "%02x%02x%02x%02x", byte(n[0]), byte(n[1]), byte(n[2]), byte(n[3]));
    return 1;
}

// Discord's themes are JSON inside the program, read when it starts: "name": "#rrggbbaa".
static int apply(const Variable *variables, size_t count) {
    static const char between[] = "\": \"#";
    int changed = 0;
    for (char *at = NULL; (at = rustcord_search(at, between, sizeof between - 1));) {
        char *digits = at + sizeof between - 1, new[9];
        size_t len = 0;
        while (len < 64 && (isalnum((unsigned char)at[-1 - (int)len]) || at[-1 - (int)len] == '-')) len++;
        if (at[-1 - (int)len] != '"' || strspn(digits, "0123456789abcdefABCDEF") != 8 || digits[8] != '"') continue;
        const Variable *variable = get(variables, count, (Span){at - len, len});
        if (variable && color(variables, count, variable->value, 0, new)) rustcord_write(digits, new, 8), changed++;
    }
    return changed;
}

void rustcord_start_custom_css(void) {
    if (!rustcord_enabled[CUSTOM_CSS]) return;
    static Variable variables[2048];
    char path[4096], *css = NULL;
    size_t capacity = 0;
    rustcord_path(path, "quick.css");
    FILE *file = fopen(path, "r");
    if (!file) return;
    if (getdelim(&css, &capacity, 0, file) > 0) {
        size_t count = parse(css, variables, sizeof variables / sizeof *variables);
        if (count) fprintf(stderr, "RustCord: %d colors changed\n", apply(variables, count));
    }
    free(css);
    fclose(file);
}
