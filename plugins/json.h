// Reads values out of JSON, without copies.
#pragma once
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *at; size_t len; } Span;

static inline const char *skip_string(const char *p, const char *end) {
    for (p++; p < end && *p != '"'; p++) if (*p == '\\') p++;
    return p + 1;
}

// Goes past the end if the value is cut short.
static inline const char *skip_value(const char *p, const char *end) {
    int depth = 0;
    while (p < end) {
        if (*p == '"') p = skip_string(p, end);
        else if (*p == '{' || *p == '[') depth++, p++;
        else if (*p == '}' || *p == ']') { if (!depth) return p; depth--, p++; }
        else if (!depth && strchr(", \t\r\n", *p)) return p;
        else { p++; continue; }
        if (!depth) return p;
    }
    return depth ? end + 1 : p;
}

static inline const char *skip_space(const char *p, const char *end) {
    while (p < end && *p && strchr(" \t\r\n", *p)) p++;
    return p;
}

static inline Span get(Span json, const char *key) {
    const char *p = skip_space(json.at, json.at + json.len), *end = json.at + json.len;
    size_t key_len = strlen(key);
    if (p >= end || *p != '{') return (Span){0};
    for (p++;;) {
        while (p < end && *p && strchr(", \t\r\n", *p)) p++;
        if (p >= end || *p != '"') return (Span){0};
        const char *name = p;
        p = skip_space(skip_string(p, end), end);
        if (p >= end || *p != ':') return (Span){0};
        int match = (size_t)(p - name) > key_len + 1 && !memcmp(name + 1, key, key_len) && name[key_len + 1] == '"';
        const char *value = skip_space(p + 1, end);
        p = skip_value(value, end);
        if (p > end) return (Span){0};
        if (match) return (Span){value, p - value};
    }
}

static inline int is_string(Span span) { return span.len >= 2 && *span.at == '"'; }

// The next object of an array. Starts with the array, and keeps what is left of it.
static inline Span next_object(Span *rest) {
    const char *p = rest->at, *end = p + rest->len;
    while (p < end && *p && strchr("[, \t\r\n", *p)) p++;
    const char *after = p < end && *p == '{' ? skip_value(p, end) : end + 1;
    if (after > end) return (Span){0};
    *rest = (Span){after, end - after};
    return (Span){p, after - p};
}

static inline int read_hex(const char *p, const char *end) {
    char digits[5] = {0}, *last;
    if (end - p < 4) return -1;
    int code = strtol(memcpy(digits, p, 4), &last, 16);
    return last == digits + 4 ? code : -1;
}

// Writes the text of a string, which never gets longer, and returns its length. It is not terminated.
static inline size_t unescape(char *text, Span string) {
    char *out = text;
    for (const char *p = string.at + 1, *end = string.at + string.len - 1; p < end;) {
        static const char escapes[] = "bfnrt", meanings[] = "\b\f\n\r\t";
        int code = (unsigned char)*p++;
        if (code != '\\' || p == end) { *out++ = code; continue; }
        code = *p++;
        const char *escape = code ? strchr(escapes, code) : NULL;
        if (code != 'u') { *out++ = escape ? meanings[escape - escapes] : code; continue; }
        code = read_hex(p, end);
        if (code < 0) continue;
        p += 4;
        if (code >> 10 == 0x36 && end - p >= 6 && p[0] == '\\' && p[1] == 'u' && read_hex(p + 2, end) >> 10 == 0x37) // Two halves of an emoji.
            code = 0x10000 + ((code & 0x3ff) << 10 | (read_hex(p + 2, end) & 0x3ff)), p += 6;
        if (code >> 11 == 0x1b) code = 0xfffd; // Only one of them.
        if (code < 0x80) { *out++ = code; continue; }
        if (code < 0x800) *out++ = 0xc0 | code >> 6;
        else {
            if (code < 0x10000) *out++ = 0xe0 | code >> 12;
            else *out++ = 0xf0 | code >> 18, *out++ = 0x80 | (code >> 12 & 63);
            *out++ = 0x80 | (code >> 6 & 63);
        }
        *out++ = 0x80 | (code & 63);
    }
    return out - text;
}

// How much of a text is valid from its start. Rust needs all of it to be.
static inline size_t text_len(const char *text) {
    const unsigned char *p = (const unsigned char *)text;
    while (*p) {
        int more = *p < 0x80 ? 0 : *p >= 0xc2 && *p < 0xe0 ? 1 : *p >= 0xe0 && *p < 0xf0 ? 2 : *p >= 0xf0 && *p < 0xf5 ? 3 : -1, found = 0;
        while (found < more && p[found + 1] >> 6 == 2) found++;
        if (found != more || (*p == 0xe0 && p[1] < 0xa0) || (*p == 0xed && p[1] > 0x9f) || (*p == 0xf0 && p[1] < 0x90) || (*p == 0xf4 && p[1] > 0x8f)) break;
        p += more + 1;
    }
    return p - (const unsigned char *)text;
}

// The text of a string, on one line, or NULL. To be freed.
static inline char *read_line(Span string) {
    char *text = is_string(string) ? malloc(string.len) : NULL;
    if (!text) return NULL;
    size_t len = unescape(text, string);
    for (size_t i = 0; i < len; i++) if ((unsigned char)text[i] < ' ') text[i] = ' ';
    text[len] = 0;
    return text;
}
