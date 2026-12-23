// Shows the badges of badges/badges.json, in RustCord's repository, on the profiles of its users.
// They are added to the profile that Discord receives, and Discord then draws them like its own,
// except that their pictures can move: GIF, WebP and APNG files. The avatar decorations of the same list
// are added too.
#define _GNU_SOURCE
#include <inttypes.h>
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
// Every picture of a page has two versions, one for HDR screens and one for others. Only the first can
// move. The end of the address, which servers do not get, tells the pictures of our badges.
#define MARK "#rustcord"
typedef struct { unsigned char kind; const char *at; size_t len; unsigned char unknown[0x11], moves; } Picture;
_Static_assert(offsetof(Picture, moves) == 0x29, "Phoenix's sizes");
static void *new_picture(uint64_t *out, Picture *picture, const void *other, int option, float width, float height);
static void *choose_picture(void *out, int when, const uint64_t *hdr, const uint64_t *normal);
enum { NEW_PICTURE, CHOOSE_PICTURE, PICTURES };
static Function pictures[PICTURES] = {
    [NEW_PICTURE] = {"new HDR picture",
        "41 56 53 48 81 ec ?? ?? ?? ?? 48 89 fb 8a 46 29 40 8a 7e 28 40 88 7c 24 52 8b 7e 24 89 7c 24 4e", new_picture, 0, NULL},
    [CHOOSE_PICTURE] = {"HDR or normal picture",
        "41 57 41 56 53 48 81 ec ?? ?? ?? ?? 49 89 ce 49 89 d7 48 89 fb 0f 10 02 0f 10 4a 10 0f 29 4c 24 50", choose_picture, 0, NULL},
};
// The address of a decoration comes from its number. Ours are names of up to 8 characters, read as a number
// that Discord never gives: its own contain a date, and these would be decades away.
typedef struct { size_t capacity; char *at; size_t len; } String;
static void *decoration_address(String *out, const void *hosts, uint64_t number, int moves, const char *variant, size_t len);
static Function decoration = {"decoration address",
    "55 41 57 41 56 53 48 81 ec ?? ?? ?? ?? 89 cd 49 89 f6 48 89 fb 48 89 54 24 20 4d 85 c0 74 ?? 4d 85 c9 74 ?? 48 8d 44 24 "
    "28 4c 89 00 4c 89 48 08 48 8d 54 24 40", decoration_address, 0, NULL};
static _Thread_local uint64_t last_picture; // If it is one of ours.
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

char *rustcord_supporters(const char *group) {
    char *list = read_list(), *result = NULL;
    size_t len;
    Span names = list ? get((Span){list, strlen(list)}, group) : (Span){0};
    const char *end = names.at + names.len;
    FILE *out = names.len && *names.at == '[' ? open_memstream(&result, &len) : NULL;
    for (const char *p = names.at; out && p < end;) {
        if (*p != '"') { p++; continue; }
        const char *next = skip_string(p, end);
        if (next > end) break;
        fprintf(out, "%s%.*s", ftell(out) ? ", " : "", (int)(next - p) - 2, p + 1);
        p = next;
    }
    if (out && (fclose(out) || !len)) free(result), result = NULL;
    free(list);
    return result;
}

static int copy(char *out, size_t size, Span string) {
    if (!is_string(string) || string.len - 2 >= size) return 0;
    snprintf(out, size, "%.*s", (int)string.len - 2, string.at + 1);
    return 1;
}

static void write_badge(FILE *out, Span badges, Span name) {
    char key[64];
    if (!copy(key, sizeof key, name)) return;
    Span badge = get(badges, key), text = get(badge, "text"), image = get(badge, "image"), link = get(badge, "link");
    if (!is_string(text) || !is_string(image)) return;
    fprintf(out, "{\"id\":\"rustcord-%s\",\"icon\":\"rustcord-%s\",\"description\":%.*s,\"icon_src\":\"%s%.*s" MARK "\"", key, key,
        (int)text.len, text.at, memmem(image.at, image.len, "://", 3) ? "" : FOLDER, (int)image.len - 2, image.at + 1);
    if (is_string(link)) fprintf(out, ",\"link\":%.*s", (int)link.len, link.at);
    fputs("},", out);
}

// Returns the badges of a user with a comma after each one, or NULL.
static char *badges_of(Span user) {
    char *list = read_list(), id[32], *result = NULL;
    size_t len;
    if (!list || !copy(id, sizeof id, user)) { free(list); return NULL; }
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

static int name_of(uint64_t number, char name[9]) {
    int len = 0;
    for (int shift = 56; shift >= 0; shift -= 8) {
        unsigned char c = number >> shift;
        if (!c && !len) continue;
        if (c != '-' && !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z')) return 0;
        name[len++] = c;
    }
    name[len] = 0;
    return len;
}

static uint64_t decoration_of(Span user) {
    char *list = read_list(), id[32], name[9];
    uint64_t number = 0;
    if (list && copy(id, sizeof id, user) && copy(name, sizeof name, get(get((Span){list, strlen(list)}, "decorations"), id)))
        for (const char *p = name; *p; p++) number = number << 8 | (unsigned char)*p;
    free(list);
    return name_of(number, name) ? number : 0;
}

// The same for the decoration, which replaces the one that the user has.
static char *add_decoration(Span json, size_t *len) {
    Span user = get(json, "user"), old = get(user, "avatar_decoration_data");
    uint64_t number = decoration.original ? decoration_of(get(user, "id")) : 0;
    char *result = NULL;
    FILE *out = number ? open_memstream(&result, len) : NULL;
    if (!out) return NULL;
    const char *at = old.len ? old.at : user.at + 1;
    fwrite(json.at, 1, at - json.at, out);
    if (!old.len) fputs("\"avatar_decoration_data\":", out);
    fprintf(out, "{\"asset\":\"rustcord\",\"sku_id\":\"%" PRIu64 "\",\"expires_at\":null}%s", number, old.len ? "" : ",");
    fwrite(at + old.len, 1, json.at + json.len - at - old.len, out);
    if (fclose(out)) free(result), result = NULL;
    return result;
}

static void *decoration_address(String *out, const void *hosts, uint64_t number, int moves, const char *variant, size_t len) {
    void *(*original)(String *, const void *, uint64_t, int, const char *, size_t) = (void *(*)(String *, const void *, uint64_t, int, const char *, size_t))decoration.original;
    char name[9], ours[sizeof FOLDER + 32];
    if (!name_of(number, name)) return original(out, hosts, number, moves, variant, len);
    len = snprintf(ours, sizeof ours, FOLDER "decorations/%s.%s", name, moves & 0xff ? "webp" : "png");
    original(out, hosts, number, moves, ours, len); // This puts the variant in the address, and only it is kept.
    const char *at = memmem(out->at, out->len, ours, len);
    if (at) memmove(out->at, at, len), out->len = len;
    return out;
}

static void *read_profile(void *out, const Reader *reader) {
    void *(*original)(void *, const Reader *) = (void *(*)(void *, const Reader *))function.original;
    size_t len;
    char *badges = add_badges(reader->json, &len);
    Span json = badges ? (Span){badges, len} : reader->json;
    char *decorated = add_decoration(json, &len);
    if (decorated) json = (Span){decorated, len};
    if (time(NULL) - refreshed > 600) rustcord_refresh_badges();
    if (json.at == reader->json.at) return original(out, reader);
    original(out, &(Reader){json, {0}, json});
    free(badges);
    free(decorated);
    if (*(const int *)out == 2) original(out, reader); // An error: the list is not valid.
    return out;
}

static void *new_picture(uint64_t *out, Picture *picture, const void *other, int option, float width, float height) {
    const size_t mark = sizeof MARK - 1;
    const char *url = picture->at + (picture->kind == 0x19 ? 16 : 0); // After the counters of an Arc<str>.
    int ours = (picture->kind == 0x18 || picture->kind == 0x19) && picture->len > mark && !memcmp(url + picture->len - mark, MARK, mark);
    if (ours) picture->moves = 1;
    ((void *(*)(uint64_t *, Picture *, const void *, int, float, float))pictures[NEW_PICTURE].original)(out, picture, other, option, width, height);
    last_picture = ours ? out[1] : 0;
    return out;
}

static void *choose_picture(void *out, int when, const uint64_t *hdr, const uint64_t *normal) {
    void *(*original)(void *, int, const uint64_t *, const uint64_t *) = (void *(*)(void *, int, const uint64_t *, const uint64_t *))pictures[CHOOSE_PICTURE].original;
    if (!last_picture || hdr[1] != last_picture) return original(out, when, hdr, normal);
    return original(out, 0, normal, hdr); // Never the first one.
}

void rustcord_start_badges(void) {
    rustcord_hook("Badges", &function, 1);
    rustcord_hook("Animated badges", pictures, PICTURES);
    rustcord_hook("Decorations", &decoration, 1);
    rustcord_refresh_badges();
}
