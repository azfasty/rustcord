// Removes trackers from the links you send.
// shortcut: not from the messages you edit, hook Phoenix's edit request too if that is missed.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include "rustcord.h"

typedef struct { size_t capacity; char *at; size_t len; } String;

__attribute__((visibility("hidden"))) size_t rustcord_unindent(char *text, size_t len);
static void *write_message(char *message, void *out);
static Function function = FUNCTION( // a new message, to JSON
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x00\x00\x00\x48\x89\xfb\x48\x8b\x57\x10", write_message, NULL);

// A name that ends with * stands for all the names that start like it. Some names only are trackers on some sites.
static const struct { const char *site, *name; } trackers[] = {
    {"", "utm_*"}, {"", "fbclid"}, {"", "gclid"}, {"", "dclid"}, {"", "gbraid"}, {"", "wbraid"}, {"", "msclkid"}, {"", "yclid"},
    {"", "ttclid"}, {"", "twclid"}, {"", "igsh"}, {"", "igshid"}, {"", "mc_cid"}, {"", "mc_eid"}, {"", "mkt_tok"}, {"", "_hsenc"},
    {"", "_hsmi"}, {"", "vero_id"}, {"", "ref_src"}, {"", "ref_url"},
    {"youtube.com", "si"}, {"youtube.com", "pp"}, {"youtube.com", "feature"}, {"youtu.be", "si"}, {"spotify.com", "si"},
    {"twitter.com", "s"}, {"twitter.com", "t"}, {"x.com", "s"}, {"x.com", "t"}, {"instagram.com", "img_index_src"},
    {"tiktok.com", "_r"}, {"tiktok.com", "_t"}, {"tiktok.com", "is_from_webapp"}, {"tiktok.com", "sender_device"},
    {"amazon.*", "pd_rd_*"}, {"amazon.*", "pf_rd_*"}, {"amazon.*", "ref_"}, {"reddit.com", "share_id"}, {"reddit.com", "rdt"},
};

// Is the host this site, or a part of it? "amazon.*" is amazon with any ending.
static int is_site(const char *host, size_t len, const char *site) {
    size_t size = strlen(site);
    if (!size) return 1;
    if (site[size - 1] == '*') {
        const char *found = memmem(host, len, site, size - 1);
        return found && (found == host || found[-1] == '.');
    }
    return len >= size && !strncasecmp(host + len - size, site, size) && (len == size || host[len - size - 1] == '.');
}

static int is_tracker(const char *host, size_t host_len, const char *name, size_t len) {
    for (size_t i = 0; i < sizeof trackers / sizeof *trackers; i++) {
        size_t size = strlen(trackers[i].name);
        int same = trackers[i].name[size - 1] == '*' ? len >= size - 1 && !strncmp(name, trackers[i].name, size - 1) : len == size && !strncmp(name, trackers[i].name, size);
        if (same && is_site(host, host_len, trackers[i].site)) return 1;
    }
    return 0;
}

static size_t length_until(const char *p, const char *end, const char *stops) {
    const char *start = p;
    while (p < end && (unsigned char)*p > ' ' && !strchr(stops, *p)) p++;
    return p - start;
}

// Shortens the text in place.
static size_t clear(char *text, size_t len) {
    const char *end = text + len, *p = text;
    char *out = text;
    while (p < end) {
        size_t scheme = end - p > 8 && !memcmp(p, "https://", 8) ? 8 : end - p > 7 && !memcmp(p, "http://", 7) ? 7 : 0;
        if (!scheme) { *out++ = *p++; continue; }
        const char *host = p + scheme, *url_end = p + length_until(p, end, "<>\"()[]{}|*`");
        while (url_end > host && strchr(".,;:!'?", url_end[-1])) url_end--;
        size_t host_len = length_until(host, url_end, "/?#:"), path = length_until(p, url_end, "?#");
        char site[256];
        if (host_len > sizeof site) host_len = sizeof site;
        memcpy(site, host, host_len); // The text moves.
        memmove(out, p, path);
        out += path;
        p += path;
        char separator = '?';
        while (p < url_end && (*p == '?' || *p == '&')) {
            size_t size = length_until(p + 1, url_end, "&#"), name = length_until(p + 1, url_end, "=&#");
            if (!is_tracker(site, host_len, p + 1, name)) {
                char first = *p;
                memmove(out, p, size + 1);
                *out = first == '?' ? '?' : separator;
                separator = '&';
                out += size + 1;
            }
            p += size + 1;
        }
        memmove(out, p, url_end - p); // The #fragment.
        out += url_end - p;
        p = url_end;
    }
    return out - text;
}

static void *write_message(char *message, void *out) {
    String *content = (String *)(message + 0xe0);
    int valid = content->at && content->len <= content->capacity;
    if (valid && rustcord_enabled[CLEAR_URLS]) content->len = clear(content->at, content->len);
    if (valid && rustcord_enabled[UNINDENT]) content->len = rustcord_unindent(content->at, content->len);
    return ((void *(*)(char *, void *))function.original)(message, out);
}

__attribute__((constructor)) static void start_clear_urls(void) {
    fputs(rustcord_hook(&function, 1) ? "RustCord: clear-urls ready\n" : "RustCord: clear-urls did not find its function\n", stderr);
}
