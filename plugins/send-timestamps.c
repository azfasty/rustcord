// Turns a time in backticks, such as `14:30`, `14h30` or `2:30 PM`, into a timestamp that Discord
// shows in the time zone of each reader. Called by clear-urls.c, since only one plugin can hook a
// function.
#define _GNU_SOURCE
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "rustcord.h"

// Reads a time that starts after a backtick and returns its length with the second backtick, or 0.
static size_t read_time(const char *p, const char *end, int *hour, int *minute) {
    const char *start = p;
    int digits = 0;
    for (*hour = 0; p < end && isdigit((unsigned char)*p) && digits < 2; p++, digits++) *hour = *hour * 10 + *p - '0';
    if (!digits || end - p < 4 || (*p != ':' && *p != 'h') || !isdigit((unsigned char)p[1]) || !isdigit((unsigned char)p[2])) return 0;
    *minute = (p[1] - '0') * 10 + p[2] - '0';
    p += 3;
    if (*p != '`') {
        if (*p == ' ') p++;
        if (end - p < 3 || tolower((unsigned char)p[1]) != 'm' || *hour < 1 || *hour > 12) return 0;
        int half = tolower((unsigned char)*p);
        if (half != 'a' && half != 'p') return 0;
        *hour = *hour % 12 + (half == 'p' ? 12 : 0);
        p += 2;
    }
    if (*p != '`' || (p + 1 < end && p[1] == '`') || *hour > 23 || *minute > 59) return 0;
    return p + 1 - start;
}

// When the clock shows it next, which can be now.
static time_t next(time_t now, int hour, int minute) {
    struct tm day;
    localtime_r(&now, &day);
    day.tm_hour = hour, day.tm_min = minute, day.tm_sec = 0, day.tm_isdst = -1;
    struct tm tomorrow = day;
    tomorrow.tm_mday++;
    time_t time = mktime(&day);
    return time + 60 <= now ? mktime(&tomorrow) : time;
}

// Returns a new text to free, or NULL if there is nothing to change.
__attribute__((visibility("hidden"))) char *rustcord_send_timestamps(const char *text, size_t len, size_t *new_len) {
    const char *end = text + len, *copied = text;
    char *result = NULL;
    FILE *out = NULL;
    for (const char *p = text; p < end; p++) {
        int hour, minute;
        size_t size = *p == '`' && (p == text || p[-1] != '`') ? read_time(p + 1, end, &hour, &minute) : 0;
        if (!size) continue;
        if (!out && !(out = open_memstream(&result, new_len))) return NULL;
        fwrite(copied, 1, p - copied, out);
        fprintf(out, "<t:%lld:t>", (long long)next(time(NULL), hour, minute));
        p += size;
        copied = p + 1;
    }
    if (!out) return NULL;
    fwrite(copied, 1, end - copied, out);
    if (!fclose(out)) return result;
    free(result);
    return NULL;
}
