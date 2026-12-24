// Shows the badges of badges/badges.json, in RustCord's repository, on the profiles of its users.
// They are added to the profile that Discord receives, and Discord then draws them like its own,
// except that their pictures can move: GIF, WebP and APNG files. The same list gives avatar decorations,
// which show everywhere.
#define _GNU_SOURCE
#include <inttypes.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <time.h>
#include "json.h"
#include "rustcord.h"

#ifndef FOLDER
#define FOLDER "https://raw.githubusercontent.com/azfasty/rustcord/main/badges/"
#endif

typedef struct { Span json; uint64_t position[2]; Span text; } Reader; // The text is the JSON too.
static void *read_profile(void *out, const Reader *reader);
static Function function = {"profile from JSON",
    SYSTEM("53 48 81 ec ?? ?? ?? ?? 48 89 fb 0f 10 06 0f 10 4e 10 0f 10 56 20 48 8d 74 24 08 0f 11 56 38 0f 11 4e 28 0f 11 46 "
    "18 31 c0 48 89 06 48 c7 46 08 01 00 00 00 48 89 46 10 c6 46 48 80 ff 15 ?? ?? ?? ?? 83 3b 02 74 ?? 48 8d 7c 24 58 "
    "ba ?? 04 00 00",
        "55 56 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 89 ce 0f 10 02 0f 10 4a 10 0f "
        "10 52 20 48 8d 95 ?? ?? ?? ?? 0f 11 52 38 0f 11 4a 28 0f 11 42 18 31 c0 48 89 02 48 c7 42 08 01 00 00 00 48 89 42 10 "
        "c6 42 48 80 e8 ?? ?? ?? ?? 90 83 3e 02 74 ?? 48 8d 4d b8 41 b8 a8 04 00 00"), read_profile, 0, NULL};
// Every picture of a page has two versions, one for HDR screens and one for others. Only the first can
// move. The end of the address, which servers do not get, tells the pictures of our badges.
#define MARK "#rustcord"
typedef struct { unsigned char kind; const char *at; size_t len; unsigned char unknown[0x11], moves; } Picture;
_Static_assert(offsetof(Picture, moves) == 0x29, "Phoenix's sizes");
static void *new_picture(uint64_t *out, Picture *picture, float width, float height, const void *other, int option); // In the order of Windows.
static void *choose_picture(void *out, int when, const uint64_t *hdr, const uint64_t *normal);
enum { NEW_PICTURE, CHOOSE_PICTURE, PICTURES };
static Function pictures[PICTURES] = {
    [NEW_PICTURE] = {"new HDR picture",
        SYSTEM("41 56 53 48 81 ec ?? ?? ?? ?? 48 89 fb 8a 46 29 40 8a 7e 28 40 88 7c 24 52 8b 7e 24 89 7c 24 4e",
        "55 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 ?? fe ff ff ff 48 89 ce 8a 85 ?? ?? ?? ?? 48 8b 8d "
        "?? ?? ?? ?? 44 8a 42 29 44 8a 4a 28"), new_picture, 0, NULL},
    [CHOOSE_PICTURE] = {"HDR or normal picture",
        SYSTEM("41 57 41 56 53 48 81 ec ?? ?? ?? ?? 49 89 ce 49 89 d7 48 89 fb 0f 10 02 0f 10 4a 10 0f 29 4c 24 50",
        "55 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 ?? fe ff ff ff 4c 89 cb 4c 89 c7 48 89 ce 49 83 38 "
        "04 75 ?? 48 83 3b 04"), choose_picture, 0, NULL},
};
// Discord looks for the look of a user everywhere it shows them. The address of a decoration then comes
// from its number. Ours are names of up to 8 characters, read as a number that Discord never gives: its
// own contain a date, and these would be decades away.
typedef struct { uint64_t decoration, number, expires, date, asset; } Look; // Only its start. The first is 2 without decoration.
typedef struct { uint64_t user, number; } Decoration;
typedef struct { size_t capacity; char *at; size_t len; } String;
static void *decoration_address(String *out, const void *hosts, uint64_t number, int moves, const char *variant, size_t len);
static void *user_look(Look *out, const void *account, uint64_t in_server, uint64_t server, uint64_t user, uint64_t now);
enum { NEW_ADDRESS, USER_LOOK, DECORATIONS };
static Function decorating[DECORATIONS] = {
    [NEW_ADDRESS] = {"decoration address",
        SYSTEM("55 41 57 41 56 53 48 81 ec ?? ?? ?? ?? 89 cd 49 89 f6 48 89 fb 48 89 54 24 20 4d 85 c0 74 ?? 4d 85 c9 74 ?? 48 8d "
        "44 24 28 4c 89 00 4c 89 48 08 48 8d 54 24 40",
        "55 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 ?? fe ff ff ff 44 89 cb 48 89 d7 48 89 ce 48 "
        "8b 85 ?? ?? ?? ?? 4c 89 45 ?? 48 85 c0 74 ?? 48 8b 8d ?? ?? ?? ?? 48 85 c9"), decoration_address, 0, NULL},
    [USER_LOOK] = {"look of a user",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 ce 4d 89 c5 48 89 cd 49 89 d7 49 89 f4 48 89 fb 48 8d 7c 24 "
        "68 4c 89 c2 ff 15 ?? ?? ?? ?? 83 7c 24 68 ff 74 ?? 48 8d bc 24 f8 00 00 00",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 66 44 0f 7f 85 ?? ?? ?? ?? 66 0f 7f "
        "bd ?? ?? ?? ?? 66 0f 7f b5 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 4d 89 ce 4c 89 c7 48 89 d3 48 89 ce 4c 8b bd "
        "?? ?? ?? ?? 48 8d 4d 48 4d 89 f8"), user_look, 0, NULL},
};
static _Atomic(Decoration *) decorations; // Ends with a zero. An old list is not freed, it may be in use.
static _Thread_local uint64_t last_picture; // If it is one of ours.
static time_t refreshed;

static void *download_list(void *unused) {
    char path[4096];
    rustcord_path(path, "badges.json");
    rustcord_download(FOLDER "badges.json", path);
    return unused;
}

void rustcord_refresh_badges(void) {
    pthread_t thread;
    refreshed = time(NULL);
    if (!pthread_create(&thread, NULL, download_list, NULL)) pthread_detach(thread);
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

static uint64_t number_of(Span string) {
    char name[9];
    uint64_t number = 0;
    if (copy(name, sizeof name, string)) for (const char *p = name; *p; p++) number = number << 8 | (unsigned char)*p;
    return name_of(number, name) ? number : 0;
}

static void read_decorations(void) {
    char *list = read_list(), id[32], *result = NULL;
    size_t len;
    Span json = list ? get((Span){list, strlen(list)}, "decorations") : (Span){0};
    const char *end = json.at + json.len;
    FILE *out = open_memstream(&result, &len);
    if (!out) { free(list); return; }
    for (const char *p = json.at, *next; json.len && *json.at == '{' && (p = memchr(p, '"', end - p)); p = next) { // The JSON is valid.
        const char *value = skip_space(skip_space(skip_string(p, end), end) + 1, end);
        next = skip_value(value, end);
        Decoration new = {copy(id, sizeof id, (Span){p, skip_string(p, end) - p}) ? strtoull(id, NULL, 10) : 0, number_of((Span){value, next - value})};
        if (new.user && new.number) fwrite(&new, sizeof new, 1, out);
    }
    fwrite(&(Decoration){0}, sizeof(Decoration), 1, out);
    if (!fclose(out)) atomic_store(&decorations, (Decoration *)result);
    free(list);
}

// Reads the list again if a download changed it.
static _Atomic time_t checked;
static void update_decorations(void) {
    static struct timespec changed;
    struct stat file;
    char path[4096];
    time_t now = time(NULL), last = atomic_load(&checked);
    if (now == last || !atomic_compare_exchange_strong(&checked, &last, now)) return;
    rustcord_path(path, "badges.json");
    if (stat(path, &file) || !memcmp(&file.st_mtim, &changed, sizeof changed)) return;
    changed = file.st_mtim;
    read_decorations();
}

static void *user_look(Look *out, const void *account, uint64_t in_server, uint64_t server, uint64_t user, uint64_t now) {
    ((void *(*)(Look *, const void *, uint64_t, uint64_t, uint64_t, uint64_t))decorating[USER_LOOK].original)(out, account, in_server, server, user, now);
    update_decorations();
    const Decoration *decoration = atomic_load(&decorations);
    while (decoration && decoration->user && decoration->user != user) decoration++;
    if (!decoration || !decoration->user) return out;
    if (out->decoration == 2) out->asset = -1; // No text. It had no value yet.
    out->decoration = 1, out->number = decoration->number, out->expires = 0;
    return out;
}

static void *decoration_address(String *out, const void *hosts, uint64_t number, int moves, const char *variant, size_t len) {
    void *(*original)(String *, const void *, uint64_t, int, const char *, size_t) = (void *(*)(String *, const void *, uint64_t, int, const char *, size_t))decorating[NEW_ADDRESS].original;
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
    char *json = add_badges(reader->json, &len);
    if (time(NULL) - refreshed > 600) rustcord_refresh_badges();
    if (!json) return original(out, reader);
    original(out, &(Reader){{json, len}, {0}, {json, len}});
    free(json);
    if (*(const int *)out == 2) original(out, reader); // An error: the list is not valid.
    return out;
}

static void *new_picture(uint64_t *out, Picture *picture, float width, float height, const void *other, int option) {
    const size_t mark = sizeof MARK - 1;
    const char *url = picture->at + (picture->kind == 0x19 ? 16 : 0); // After the counters of an Arc<str>.
    int ours = (picture->kind == 0x18 || picture->kind == 0x19) && picture->len > mark && !memcmp(url + picture->len - mark, MARK, mark);
    if (ours) picture->moves = 1;
    ((void *(*)(uint64_t *, Picture *, float, float, const void *, int))pictures[NEW_PICTURE].original)(out, picture, width, height, other, option);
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
    rustcord_hook("Decorations", decorating, DECORATIONS);
    rustcord_refresh_badges();
}
