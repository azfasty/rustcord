// Removes the indentation that all the lines of a code block share, in the messages you send. clear-urls.c calls it: only one
// plugin can hook a function.
#define _GNU_SOURCE
#include <string.h>
#include "rustcord.h"

static size_t indentation(const char *line, const char *end) {
    const char *p = line;
    while (p < end && (*p == ' ' || *p == '\t')) p++;
    return p - line;
}

static const char *next_line(const char *p, const char *end) {
    const char *line = memchr(p, '\n', end - p);
    return line ? line + 1 : end;
}

// Shortens the text in place.
__attribute__((visibility("hidden"))) size_t rustcord_unindent(char *text, size_t len) {
    char *end = text + len, *out = text, *p = text, *open, *close;
    while ((open = memmem(p, end - p, "```", 3)) && (close = memmem(open + 3, end - open - 3, "```", 3))) {
        char *code = (char *)next_line(open, close);
        const char *first = NULL;
        size_t common = 0;
        for (const char *line = code; line < close; line = next_line(line, close)) {
            size_t size = indentation(line, close), same = 0;
            if (line + size == close || line[size] == '\n') continue; // Blank.
            if (!first) first = line, common = size;
            while (same < common && same < size && line[same] == first[same]) same++;
            common = same;
        }
        memmove(out, p, code - p);
        out += code - p;
        for (const char *line = code, *next; line < close; line = next) {
            next = next_line(line, close);
            size_t size = indentation(line, next), removed = size < common ? size : common;
            memmove(out, line + removed, next - line - removed);
            out += next - line - removed;
        }
        memmove(out, close, 3);
        out += 3;
        p = close + 3;
    }
    memmove(out, p, end - p);
    return out + (end - p) - text;
}
