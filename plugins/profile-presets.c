// Saves your whole profile, to put it back later with one click. Each preset is a folder of
// ~/.config/rustcord/presets, with the avatar, the banner, and the rest in profile.json. Only what is
// different is sent to Discord, since it limits how often a profile can change.
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "json.h"
#include "rustcord.h"

#ifndef CDN
#define CDN "https://cdn.discordapp.com"
#endif

enum { ACCOUNT, PROFILE, TAG, REQUESTS };
static const struct { int method; const char *path; } requests[REQUESTS] = {
    [ACCOUNT] = {PATCH, "/users/@me"}, [PROFILE] = {PATCH, "/users/@me/profile"}, [TAG] = {PUT, "/users/@me/clan"}};

// The name that Discord wants, which is also the one in profile.json, and where the profile that it gives has the same thing.
// What has the same label in a row is one thing for users, and is sent together.
enum { AVATAR = 1, BANNER = 8, COLOR = 10, COLORS, HAS_TAG = 13, FIELDS = 15 };
static const struct { const char *name, *label, *place[3]; int request; } fields[FIELDS] = {
    {"global_name", "name", {"user", "global_name"}, ACCOUNT},
    [AVATAR] = {"avatar", "avatar", {"user", "avatar"}, ACCOUNT},
    {"avatar_decoration_sku_id", "decoration", {"user", "avatar_decoration_data", "sku_id"}, ACCOUNT},
    {"nameplate_sku_id", "nameplate", {"user", "collectibles", "nameplate"}, ACCOUNT}, // An object, that has a sku_id.
    {"display_name_font_id", "name style", {"user", "display_name_styles", "font_id"}, ACCOUNT},
    {"display_name_effect_id", "name style", {"user", "display_name_styles", "effect_id"}, ACCOUNT},
    {"display_name_colors", "name style", {"user", "display_name_styles", "colors"}, ACCOUNT},
    {"pronouns", "pronouns", {"user_profile", "pronouns"}, PROFILE},
    [BANNER] = {"banner", "banner", {"user", "banner"}, PROFILE},
    {"bio", "about me", {"user_profile", "bio"}, PROFILE},
    [COLOR] = {"accent_color", "banner color", {"user_profile", "accent_color"}, PROFILE},
    [COLORS] = {"theme_colors", "colors", {"user_profile", "theme_colors"}, PROFILE},
    {"profile_effect_id", "effect", {"user_profile", "profile_effect", "id"}, PROFILE},
    [HAS_TAG] = {"identity_enabled", "server tag", {"user", "primary_guild", "identity_enabled"}, TAG},
    {"identity_guild_id", "server tag", {"user", "primary_guild", "identity_guild_id"}, TAG},
};
typedef struct { Span values[FIELDS]; } Profile; // As JSON. What a preset does not have is not changed.

// The one thing that is being done. Its functions run one after the other, on several threads.
static atomic_int is_busy;
static char state[300];
static struct {
    uint64_t user;
    char name[256], *preset, *before, *after; // The three are JSON, of the preset and of Discord.
    int step, things, is_split, has_sent, has_failed, uploads[FIELDS]; // The first three are explained below.
} job;

static void preset_path(char path[4096], const char *name, const char *file) {
    char inside[1024];
    snprintf(inside, sizeof inside, "presets/%s%s%s", name, *file ? "/" : "", file);
    rustcord_path(path, inside);
}

static int is_null(Span value) { return value.len == 4 && !memcmp(value.at, "null", 4); }

static Profile from_discord(const char *json) {
    static const Span none = {"null", 4}, no = {"false", 5};
    Profile profile;
    for (int n = 0; n < FIELDS; n++) {
        Span value = {json, strlen(json)};
        for (int i = 0; i < 3 && fields[n].place[i]; i++) value = get(value, fields[n].place[i]);
        if (value.len && *value.at == '{') value = get(value, "sku_id");
        if (!value.len || is_null(value)) value = n == HAS_TAG ? no : none;
        profile.values[n] = value;
    }
    return profile;
}

static Profile from_preset(const char *json) {
    Profile profile;
    for (int n = 0; n < FIELDS; n++) profile.values[n] = get((Span){json, strlen(json)}, fields[n].name);
    return profile;
}

// Whether two values mean the same, since a preset can be edited by hand.
static int is_same(Span a, Span b) {
    if (is_string(a) && is_string(b)) {
        char *first = malloc(a.len), *second = malloc(b.len);
        size_t len = first ? unescape(first, a) : 0;
        int result = first && second && unescape(second, b) == len && !memcmp(first, second, len);
        free(first), free(second);
        return result;
    }
    const char *p = a.at, *q = b.at, *p_end = p + a.len, *q_end = q + b.len;
    for (;; p++, q++) {
        p = skip_space(p, p_end), q = skip_space(q, q_end);
        if (p >= p_end || q >= q_end) return p >= p_end && q >= q_end;
        if (*p != *q) return 0;
    }
}

static char *read_file(const char *path) {
    char *text = NULL;
    size_t capacity = 0;
    FILE *file = fopen(path, "r");
    if (!file) return NULL;
    if (getdelim(&text, &capacity, 0, file) < 0) free(text), text = NULL;
    fclose(file);
    return text;
}

static char *read_preset(const char *name) {
    char path[4096];
    preset_path(path, name, "profile.json");
    char *json = read_file(path);
    if (json && *json == '{' && !json[text_len(json)]) return json;
    free(json);
    return NULL;
}

static int write_preset(const char *name, const Profile *profile) {
    char path[4096], temporary[4100];
    const char *before = "{\n";
    preset_path(path, name, "profile.json");
    snprintf(temporary, sizeof temporary, "%s.new", path);
    FILE *file = fopen(temporary, "w");
    if (!file) return 0;
    for (int n = 0; n < FIELDS; n++)
        if (profile->values[n].at) fprintf(file, "%s  \"%s\": %.*s", before, fields[n].name, (int)profile->values[n].len, profile->values[n].at), before = ",\n";
    fputs("\n}\n", file);
    return !fclose(file) && !rename(temporary, path);
}

static int is_before(struct timespec a, struct timespec b) { return a.tv_sec != b.tv_sec ? a.tv_sec < b.tv_sec : a.tv_nsec < b.tv_nsec; }

// The avatar or the banner of a preset, which can have any of these names. If there are several, the last one that was added.
static int find_picture(char path[4096], const char *name, int field, struct timespec *time) {
    static const char *const types[] = {"png", "gif", "jpg", "jpeg", "webp"};
    int found = 0;
    for (size_t i = 0; i < sizeof types / sizeof *types; i++) {
        char file[32], other[4096];
        struct stat info;
        snprintf(file, sizeof file, "%s.%s", fields[field].name, types[i]);
        preset_path(other, name, file);
        if (stat(other, &info) || (found && is_before(info.st_mtim, *time))) continue;
        found = 1, *time = info.st_mtim;
        strcpy(path, other);
    }
    return found;
}

// Whether someone put another picture in the preset since it was written.
static int is_replaced(const char *name, int field) {
    char path[4096], picture[4096];
    struct timespec time;
    struct stat info;
    preset_path(path, name, "profile.json");
    return find_picture(picture, name, field, &time) && !stat(path, &info) && is_before(info.st_mtim, time);
}

static int write_picture(FILE *out, const char *name, int field) {
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char path[4096], start[12] = {0};
    struct timespec time;
    unsigned char bytes[3] = {0};
    FILE *file = find_picture(path, name, field, &time) ? fopen(path, "r") : NULL;
    if (!file) return 0;
    size_t len = fread(start, 1, sizeof start, file);
    const char *type = len < sizeof start ? NULL : !memcmp(start, "\x89PNG", 4) ? "png" : !memcmp(start, "GIF8", 4) ? "gif" : !memcmp(start, "\xff\xd8", 2) ? "jpeg" :
        !memcmp(start, "RIFF", 4) && !memcmp(start + 8, "WEBP", 4) ? "webp" : NULL;
    rewind(file);
    if (type) fprintf(out, "\"data:image/%s;base64,", type);
    for (; type && (len = fread(bytes, 1, 3, file)); memset(bytes, 0, 3)) {
        uint32_t bits = bytes[0] << 16 | bytes[1] << 8 | bytes[2];
        for (size_t i = 0; i < 4; i++) fputc(i > len ? '=' : digits[bits >> (18 - 6 * i) & 63], out);
    }
    if (type) fputc('"', out);
    fclose(file);
    return !!type;
}

__attribute__((format(printf, 2, 3)))
static void finish(int is_error, const char *format, ...) {
    char *message;
    va_list values;
    va_start(values, format);
    if (vasprintf(&message, format, values) >= 0) rustcord_show(is_error, "UserCircle", message), free(message);
    va_end(values);
    free(job.preset), free(job.before), free(job.after);
    memset(&job, 0, sizeof job);
    is_busy = 0;
}

static int start(const char *doing, const char *name) {
    if (atomic_exchange(&is_busy, 1)) return 0;
    snprintf(state, sizeof state, "%s%s%s", doing, *name ? " " : "", name);
    return 1;
}

static int get_profile(const Client *client, AnswerHandler answer) {
    char path[64];
    snprintf(path, sizeof path, "/users/%" PRIu64 "/profile", client->user);
    return rustcord_request(client, GET, path, NULL, answer, NULL);
}

// Tells why Discord refuses, or does nothing if it accepts.
static int is_refused(const Answer *answer) {
    char status[64];
    if (answer->status >= 200 && answer->status < 300) return 0;
    snprintf(status, sizeof status, answer->status ? "Discord refused this change (%d)." : "Discord did not answer.", answer->status);
    rustcord_show(1, NULL, *answer->message ? answer->message : status);
    return 1;
}

static char *copy_profile(const Answer *answer) {
    Span json = {answer->json, answer->len};
    return get(json, "user").len && get(json, "user_profile").len ? strndup(answer->json, answer->len) : NULL;
}

// Saving.

static int is_code(Span value) { // Of a picture, such as "a_0123456789abcdef".
    for (size_t i = 1; i + 1 < value.len; i++) if (!isalnum((unsigned char)value.at[i]) && value.at[i] != '_') return 0;
    return is_string(value) && value.len > 2 && value.len < 100;
}

static int download(const char *name, int field, Span value) {
    char file[32], path[4096], command[512];
    int is_moving = value.len > 3 && !memcmp(value.at + 1, "a_", 2);
    if (is_null(value)) return 1;
    if (!is_code(value)) return 0;
    snprintf(file, sizeof file, "%s.%s", fields[field].name, is_moving ? "gif" : "png");
    preset_path(path, name, file);
    snprintf(command, sizeof command, "exec curl -fsSL --max-time 60 -o \"$0\" '" CDN "/%ss/%" PRIu64 "/%.*s.%s?size=4096'", fields[field].name, job.user, (int)value.len - 2, value.at + 1, is_moving ? "gif" : "png");
    return !rustcord_run(command, path);
}

static void remove_preset(const char *name) {
    char path[4096];
    struct timespec time;
    preset_path(path, name, "profile.json"), unlink(path);
    while (find_picture(path, name, AVATAR, &time) && !unlink(path)) {}
    while (find_picture(path, name, BANNER, &time) && !unlink(path)) {}
    preset_path(path, name, ""), rmdir(path); // Stays if there is anything else in it.
}

static void *save(void *unused) {
    char path[4096], name[32];
    Profile profile = from_discord(job.before);
    rustcord_path(path, "presets");
    mkdir(path, 0700);
    for (int n = 1;; n++) {
        snprintf(name, sizeof name, "Preset %d", n);
        preset_path(path, name, "");
        if (!mkdir(path, 0700)) break;
        if (errno != EEXIST) { finish(1, "The preset could not be saved: %s.", strerror(errno)); return unused; }
    }
    if (download(name, AVATAR, profile.values[AVATAR]) && download(name, BANNER, profile.values[BANNER]) && write_preset(name, &profile)) finish(0, "Your profile is saved as %s.", name);
    else remove_preset(name), finish(1, "The preset could not be saved.");
    return unused;
}

static void save_answered(const Answer *answer, void *data) {
    pthread_t thread;
    job.before = is_refused(answer) ? NULL : copy_profile(answer);
    if (!job.before || pthread_create(&thread, NULL, save, data)) finish(1, "The preset could not be saved."); // Not on this thread, since pictures take time.
    else pthread_detach(thread);
}

void rustcord_save_preset(void *window, void *app) {
    Client client;
    if (!start("Saving", "")) return;
    int has_client = rustcord_shown_client(window, app, &client);
    job.user = has_client ? client.user : 0;
    if (!has_client || !get_profile(&client, save_answered)) finish(1, "The preset could not be saved.");
}

// Applying: Discord gives the profile, then gets what is different in up to three requests, then gives it again to check.
// If it refuses a request, it gets the things that were in it again, one at a time, to change all those that it accepts.

static int is_together(int a, int b) { return !strcmp(fields[a].label, fields[b].label); }

static int is_different(const Profile *preset, const Profile *now, int field) {
    int is_picture = field == AVATAR || field == BANNER;
    return preset->values[field].at && (!is_same(preset->values[field], now->values[field]) || (is_picture && is_replaced(job.name, field)));
}

// The JSON of a request, for everything or for one thing alone, or NULL if there is nothing to change.
static char *changes(int request, int alone) {
    Profile preset = from_preset(job.preset), now = from_discord(job.before);
    char *json = NULL;
    size_t len;
    const char *last = "";
    job.things = 0;
    if (alone > 0 && is_together(alone, alone - 1)) return NULL; // It was sent with the previous one.
    FILE *out = open_memstream(&json, &len);
    if (!out) return NULL;
    for (int n = 0; n < FIELDS; n++) {
        int is_changed = 0, is_picture = n == AVATAR || n == BANNER;
        for (int other = 0; other < FIELDS; other++) is_changed |= is_together(n, other) && is_different(&preset, &now, other);
        if (fields[n].request != request || !is_changed || !preset.values[n].at || (alone >= 0 && !is_together(n, alone))) continue;
        long start = ftell(out);
        int is_known = job.uploads[n];
        fprintf(out, "%s\"%s\":", job.things ? "," : "{", fields[n].name);
        if (!is_picture || (is_null(preset.values[n]) && !is_replaced(job.name, n))) fwrite(preset.values[n].at, 1, preset.values[n].len, out);
        else if (job.uploads[n] = 1, !write_picture(out, job.name, n)) { // The rest can still change.
            job.has_failed = 1, fseek(out, start, SEEK_SET);
            if (!is_known) rustcord_show(1, NULL, n == AVATAR ? "The avatar of this preset cannot be read." : "The banner of this preset cannot be read.");
            continue;
        }
        job.things += !!strcmp(last, fields[n].label), last = fields[n].label;
    }
    fputc('}', out);
    if (fclose(out) || !job.things) free(json), json = NULL;
    return json;
}

static void check_answered(const Answer *answer, void *data) {
    char *missing = NULL;
    size_t len;
    (void)data;
    job.after = is_refused(answer) ? NULL : copy_profile(answer);
    if (!job.after) { finish(1, "%s could not be checked.", job.name); return; }
    Profile preset = from_preset(job.preset), now = from_discord(job.after), before = from_discord(job.before);
    // A picture that was uploaded gets a new code, and is not sent again if the profile has it. Without a new code, it is still to be sent.
    int is_changed = 0;
    for (int n = 0; n < FIELDS; n++)
        if (job.uploads[n]) is_changed = 1, preset.values[n] = is_same(before.values[n], now.values[n]) || is_null(now.values[n]) ? (Span){"\"\"", 2} : now.values[n];
    if (is_changed) write_preset(job.name, &preset);
    FILE *out = open_memstream(&missing, &len);
    if (!out) { finish(1, "%s could not be checked.", job.name); return; }
    const char *last = "";
    for (int n = 0; n < FIELDS; n++)
        if (is_different(&preset, &now, n) && strcmp(last, fields[n].label)) fprintf(out, "%s%s", *last ? ", " : "", fields[n].label), last = fields[n].label;
    fclose(out);
    if (len) finish(1, "Discord did not change: %s.", missing);
    else finish(0, "%s is now your profile.", job.name);
    free(missing);
}

static void change_next(const Client *client);
static void change_answered(const Answer *answer, void *data) {
    (void)data;
    if ((answer->status == 400 || answer->status == 403) && job.things > 1) job.is_split = 1;
    else if (is_refused(answer) && (answer->status == 429 || !answer->status)) job.step = REQUESTS * (FIELDS + 1); // Discord wants fewer requests, or is not there.
    change_next(answer->client);
}

static void change_next(const Client *client) {
    while (job.step < REQUESTS * (FIELDS + 1)) {
        int request = job.step / (FIELDS + 1), alone = job.step % (FIELDS + 1) - 1;
        job.step++;
        if (alone < 0) job.is_split = 0;
        else if (!job.is_split) continue;
        char *json = changes(request, alone);
        if (!json) continue;
        int is_sent = rustcord_request(client, requests[request].method, requests[request].path, json, change_answered, NULL);
        free(json);
        if (is_sent) { job.has_sent = 1; return; }
        job.has_failed = 1, rustcord_show(1, NULL, "A part of this preset cannot be read.");
    }
    if (!job.has_sent && job.has_failed) finish(1, "%s could not be applied.", job.name);
    else if (!job.has_sent) finish(0, "%s is already your profile.", job.name);
    else if (!get_profile(client, check_answered)) finish(1, "%s could not be checked.", job.name);
}

static void apply_answered(const Answer *answer, void *data) {
    (void)data;
    job.before = is_refused(answer) ? NULL : copy_profile(answer);
    if (job.before) change_next(answer->client);
    else finish(1, "%s could not be applied.", job.name);
}

void rustcord_apply_preset(const char *name, void *window, void *app) {
    Client client;
    if (!start("Applying", name)) return;
    snprintf(job.name, sizeof job.name, "%s", name);
    job.preset = read_preset(name);
    if (!job.preset || !rustcord_shown_client(window, app, &client) || !get_profile(&client, apply_answered)) finish(1, "%s could not be applied.", job.name);
}

void rustcord_delete_preset(const char *name) {
    if (!is_busy) remove_preset(name);
}

const char *rustcord_preset_state(void) { return is_busy ? state : NULL; }

// "Azfa: avatar, banner, colors"
static char *describe(const char *json) {
    Profile profile = from_preset(json);
    char *name = read_line(profile.values[0]), *text = NULL;
    size_t len;
    FILE *out = open_memstream(&text, &len);
    const char *before = name && *name ? ": " : "", *last = "";
    if (out) fputs(name ? name : "", out);
    free(name);
    for (int n = 1; out && n < FIELDS; n++) {
        Span value = profile.values[n];
        if (!value.len || is_null(value) || *value.at == 'f' || (is_string(value) && value.len == 2 && n != AVATAR && n != BANNER) || !strcmp(last, fields[n].label)) continue;
        fprintf(out, "%s%s", before, fields[n].label);
        before = ", ", last = fields[n].label;
    }
    return !out || fclose(out) ? NULL : text;
}

// The first of the two colors, or the one of the banner, or -1.
static int color_of(const char *json) {
    Profile profile = from_preset(json);
    Span colors = profile.values[COLORS], color = profile.values[COLOR];
    if (colors.len > 1 && *colors.at == '[') color = (Span){colors.at + 1, colors.len - 1};
    return color.len && isdigit((unsigned char)*color.at) ? strtol(color.at, NULL, 10) & 0xffffff : -1;
}

static int is_visible(const struct dirent *entry) { return *entry->d_name != '.'; }

const Preset *rustcord_presets(size_t *count) {
    static Preset *shown;
    static size_t shown_count;
    char path[4096];
    struct dirent **entries;
    rustcord_path(path, "presets");
    int found = scandir(path, &entries, is_visible, versionsort), is_new = 0;
    Preset *list = calloc(found > 0 ? found : 1, sizeof *list);
    size_t len = 0;
    for (int i = 0; i < found; i++) {
        char *json = list && !entries[i]->d_name[text_len(entries[i]->d_name)] ? read_preset(entries[i]->d_name) : NULL, *content = json ? describe(json) : NULL;
        Preset *before = len < shown_count ? &shown[len] : NULL;
        int color = json ? color_of(json) : -1;
        if (content && before && !strcmp(before->name, entries[i]->d_name) && !strcmp(before->content, content) && before->color == color) list[len++] = *before;
        else if (content) {
            char *name = NULL, *text, *ids[2];
            if (asprintf(&ids[0], "rustcord-apply-%s", entries[i]->d_name) >= 0 && asprintf(&ids[1], "rustcord-delete-%s", entries[i]->d_name) >= 0 && (name = strdup(entries[i]->d_name)) && (text = strdup(content)))
                list[len++] = (Preset){name, text, ids[0], ids[1], color}, is_new = 1;
        }
        free(content), free(json), free(entries[i]);
    }
    if (found >= 0) free(entries);
    if (list && (is_new || len != shown_count)) shown = list, shown_count = len;
    else free(list);
    *count = shown_count;
    return shown;
}
