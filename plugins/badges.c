// Shows the badges of badges/badges.json, in RustCord's repository, on the profiles of its users.
// They are added to the profile that Discord receives, and Discord then draws them like its own.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "json.h"
#include "rustcord.h"

#ifndef FOLDER
#define FOLDER "https://raw.githubusercontent.com/azfasty/rustcord/main/badges/"
#endif

typedef struct { Span json; uint64_t position[2]; Span text; } Reader; // The text is the JSON too.
static void *read_profile(void *out, const Reader *reader);
static Function function = {"profile from JSON",
    "53 48 81 ec ?? ?? ?? ?? 48 89 fb 0f 10 06 0f 10 4e 10 0f 10 56 20 48 8d 74 24 08 0f 11 56 38 0f 11 4e 28 0f 11 46 "
    "18 31 c0 48 89 06 48 c7 46 08 01 00 00 00 48 89 46 10 c6 46 48 80 ff 15 ?? ?? ?? ?? 83 3b 02 74 ?? 48 8d 7c 24 58 "
    "ba a8 04 00 00", read_profile, 0, NULL};
static time_t refreshed;

void rustcord_refresh_badges(void) {
    char path[4096];
    refreshed = time(NULL);
    rustcord_path(path, "badges.json");
    rustcord_run("(curl -fsSL --max-time 20 -o \"$0.new\" " FOLDER "badges.json && mv \"$0.new\" \"$0\") &", path);
}

static char *read_list(void) {
    char path[4096], *text = NULL;
    size_t capacity = 0;
    rustcord_path(path, "badges.json");
    FILE *file = fopen(path, "r");
    if (!file) return NULL;
    if (getdelim(&text, &capacity, 0, file) < 0) free(text), text = NULL;
    fclose(file);
    return text;
}

static void write_badge(FILE *out, Span badges, Span name) {
    char key[64];
    if (name.len - 2 >= sizeof key) return;
    snprintf(key, sizeof key, "%.*s", (int)name.len - 2, name.at + 1);
    Span badge = get(badges, key), text = get(badge, "text"), image = get(badge, "image"), link = get(badge, "link");
    if (!is_string(text) || !is_string(image)) return;
    fprintf(out, "{\"id\":\"rustcord-%s\",\"icon\":\"rustcord-%s\",\"description\":%.*s,\"icon_src\":\"%s%.*s", key, key,
        (int)text.len, text.at, memmem(image.at, image.len, "://", 3) ? "" : FOLDER, (int)image.len - 1, image.at + 1);
    if (is_string(link)) fprintf(out, ",\"link\":%.*s", (int)link.len, link.at);
    fputs("},", out);
}

// Returns the badges of a user with a comma after each one, or NULL.
static char *badges_of(Span user) {
    char *list = read_list(), id[32], *result = NULL;
    size_t len;
    if (!list || !is_string(user) || user.len - 2 >= sizeof id) { free(list); return NULL; }
    snprintf(id, sizeof id, "%.*s", (int)user.len - 2, user.at + 1);
    Span json = {list, strlen(list)}, names = get(get(json, "users"), id), badges = get(json, "badges");
    const char *end = names.at + names.len;
    FILE *out = names.len ? open_memstream(&result, &len) : NULL;
    for (const char *p = names.at; out && p < end;) {
        if (*p != '"') { p++; continue; }
        const char *next = skip_string(p, end);
        if (next > end) break;
        write_badge(out, badges, (Span){p, next - p});
        p = next;
    }
    if (out && (fclose(out) || !len)) free(result), result = NULL;
    free(list);
    return result;
}

// The new profile, or NULL if it does not change.
static char *add_badges(Span json, size_t *len) {
    Span old = get(json, "badges");
    if (!old.len || *old.at != '[' || memmem(old.at, old.len, "\"rustcord-", 10)) return NULL; // Discord saves profiles.
    char *ours = badges_of(get(get(json, "user"), "id")), *result = NULL;
    FILE *out = ours ? open_memstream(&result, len) : NULL;
    if (out) {
        const char *first = skip_space(old.at + 1, old.at + old.len);
        size_t size = strlen(ours);
        fwrite(json.at, 1, old.at + 1 - json.at, out);
        fwrite(ours, 1, *first == ']' ? size - 1 : size, out);
        fwrite(first, 1, json.at + json.len - first, out);
        if (fclose(out)) free(result), result = NULL;
    }
    free(ours);
    return result;
}

static void *read_profile(void *out, const Reader *reader) {
    void *(*original)(void *, const Reader *) = (void *(*)(void *, const Reader *))function.original;
    size_t len;
    char *json = rustcord_enabled[BADGES] ? add_badges(reader->json, &len) : NULL;
    if (rustcord_enabled[BADGES] && time(NULL) - refreshed > 600) rustcord_refresh_badges();
    if (!json) return original(out, reader);
    original(out, &(Reader){{json, len}, {0}, {json, len}});
    free(json);
    if (*(const int *)out == 2) original(out, reader); // An error: the list is not valid.
    return out;
}

void rustcord_start_badges(void) {
    rustcord_hook("Badges", &function, 1);
    if (rustcord_enabled[BADGES]) rustcord_refresh_badges();
}
