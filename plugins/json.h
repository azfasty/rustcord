// Reads values out of JSON, without copies.
#pragma once
#include <stddef.h>
#include <string.h>

typedef struct { const char *at; size_t len; } Span;

static const char *skip_string(const char *p, const char *end) {
    for (p++; p < end && *p != '"'; p++) if (*p == '\\') p++;
    return p + 1;
}

// Goes past the end if the value is cut short.
static const char *skip_value(const char *p, const char *end) {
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

static const char *skip_space(const char *p, const char *end) {
    while (p < end && *p && strchr(" \t\r\n", *p)) p++;
    return p;
}

static Span get(Span json, const char *key) {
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

static int is_string(Span span) { return span.len >= 2 && *span.at == '"'; }
