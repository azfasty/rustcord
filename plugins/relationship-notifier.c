// Tells you when a friend removes you, or when you are removed from a server or a group. Your friends,
// servers and groups are kept in a file, to also tell what happened while Discord was closed.
#define _GNU_SOURCE
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "json.h"
#include "rustcord.h"

typedef struct { char unknown[0x120]; Span json; } Source;
typedef struct { char unknown[0xb8]; const char *url; size_t len; char more[0x30]; unsigned char method; } Request; // Only its start.
_Static_assert(offsetof(Source, json) == 0x120 && offsetof(Request, method) == 0xf8, "Phoenix's sizes");
enum { DELETE = 4 };

static void *read_ready(void *out, Source *source);
static void *send_request(void *out, Request *request, void *context);
static Function functions[] = {
    {"everything from JSON",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 89 f3 49 89 fe 48 89 f7 48 c7 c6 ff ff ff ff ff 15 ?? ?? ?? ?? 80 "
        "bb 3a 01 00 00 0f 0f 85|"
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 c7 04 24 00 00 00 00 50 48 89 f3 49 89 fe 48 89 f7 48 c7 c6 ff ff "
        "ff ff ff 15 ?? ?? ?? ?? 80 bb 3a 01 00 00 0f 0f 85", read_ready, 0, NULL},
    {"send a request",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 c7 04 24 00 00 00 00 48 81 ec ?? ?? ?? ?? 49 89 d4 48 89 f3 49 89 "
        "fe 0f b6 86 ?? 01 00 00 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 4c 89 64 24 08 66 c7 83 "
        "?? 01 00 00 01 00 4c 8d bb ?? 01 00 00 48 8d ab ?? 01 00 00 ba 68 01 00 00|"
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 d4 48 89 f3 49 89 fe 0f b6 86 ?? 01 00 00 48 8d 0d ?? ?? ?? ?? "
        "48 63 04 81 48 01 c8 ff e0 4c 89 64 24 10 45 31 ff 44 88 bb ?? 01 00 00 66 c7 83 ?? 01 00 00 01 01 4c 8d ab ?? 01 00 00 "
        "48 8d ab ?? 01 00 00 ba 68 01 00 00", send_request, 0, NULL},
};
static int started; // Where a request keeps what is done: the function starts by reading it.

enum { FRIEND = 'f', REQUEST = 'r', SERVER = 's', GROUP = 'g' }; // How the file calls them.
typedef struct { uint64_t id; int kind; char *name; Span people; } Known; // The name can be NULL. The people are only there for ready().
typedef struct { Known *at; size_t count, capacity; int changed; } List; // Changed since the file was written.
typedef struct { uint64_t id; List known; } Account;
static Account accounts[16]; // Discord keeps the ones you switch between connected.
static uint64_t own[32]; // What you removed yourself.
static size_t next_own;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static uint64_t number(Span id) { return is_string(id) ? strtoull(id.at + 1, NULL, 10) : 0; }

static int is_array(Span span) { return span.len >= 2 && *span.at == '['; }

// The next object of an array. Starts with the array, and keeps what is left of it.
static Span next(Span *rest) {
    const char *p = rest->at, *end = p + rest->len;
    while (p < end && *p && strchr("[, \t\r\n", *p)) p++;
    const char *after = p < end && *p == '{' ? skip_value(p, end) : end + 1;
    if (after > end) return (Span){0};
    *rest = (Span){after, end - after};
    return (Span){p, after - p};
}

static int hex(const char *p, const char *end) {
    char digits[5] = {0}, *last;
    if (end - p < 4) return -1;
    int code = strtol(memcpy(digits, p, 4), &last, 16);
    return last == digits + 4 ? code : -1;
}

// The text of a JSON string, on one line.
static char *decoded(Span string) {
    char *text = is_string(string) ? malloc(string.len) : NULL, *out = text; // It never gets longer.
    if (!text) return NULL;
    for (const char *p = string.at + 1, *end = string.at + string.len - 1; p < end;) {
        int code = (unsigned char)*p++;
        if (code != '\\' || p == end) { *out++ = code < ' ' ? ' ' : code; continue; }
        code = *p++;
        if (code != 'u') { *out++ = strchr("bfnrt", code) ? ' ' : code; continue; }
        code = hex(p, end);
        if (code < 0) continue;
        p += 4;
        if (code >> 10 == 0x36 && end - p >= 6 && p[0] == '\\' && p[1] == 'u' && hex(p + 2, end) >> 10 == 0x37) // Two halves of an emoji.
            code = 0x10000 + ((code & 0x3ff) << 10 | (hex(p + 2, end) & 0x3ff)), p += 6;
        if (code < 0x80) *out++ = code < ' ' ? ' ' : code;
        else {
            if (code < 0x800) *out++ = 0xc0 | code >> 6;
            else {
                if (code < 0x10000) *out++ = 0xe0 | code >> 12;
                else *out++ = 0xf0 | code >> 18, *out++ = 0x80 | (code >> 12 & 63);
                *out++ = 0x80 | (code >> 6 & 63);
            }
            *out++ = 0x80 | (code & 63);
        }
    }
    *out = 0;
    return text;
}

// "Alice (alice123)", since anyone can take the first name.
static char *user_name(Span user) {
    char *unique = decoded(get(user, "username")), *shown = decoded(get(user, "global_name")), *both = NULL;
    if (!unique || !shown || !*shown) { free(shown); return unique; }
    if (!strcasecmp(unique, shown)) { free(unique); return shown; }
    if (asprintf(&both, "%s (%s)", shown, unique) < 0) both = NULL;
    free(unique), free(shown);
    return both;
}

// Groups without a name have the ones of their people: "Alice, Bob".
static void add_person(char **group, Span user) {
    char *shown = decoded(get(user, "global_name")), *all = NULL;
    if (!shown || !*shown) free(shown), shown = decoded(get(user, "username"));
    if (!shown) return;
    if (asprintf(&all, "%s%s%s", *group ? *group : "", *group && **group ? ", " : "", shown) < 0) all = NULL;
    if (all) free(*group), *group = all;
    free(shown);
}

// With 0, a free place.
static Account *account(uint64_t id) {
    for (size_t i = 0; i < sizeof accounts / sizeof *accounts; i++) if (accounts[i].id == id) return &accounts[i];
    return NULL;
}

static Known *find(const List *list, uint64_t id) {
    for (size_t i = 0; i < list->count; i++) if (list->at[i].id == id) return &list->at[i];
    return NULL;
}

// Takes the name. The one of before stays if there is none.
static void add(List *list, int kind, uint64_t id, char *name) {
    Known *old = id ? find(list, id) : NULL;
    if (name && !*name) free(name), name = NULL;
    if (old) {
        list->changed |= old->kind != kind || (name && (!old->name || strcmp(old->name, name)));
        old->kind = kind;
        if (name) free(old->name), old->name = name;
        return;
    }
    if (id && list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 256;
        Known *at = realloc(list->at, capacity * sizeof *at);
        if (at) list->at = at, list->capacity = capacity;
    }
    if (!id || list->count == list->capacity) { free(name); return; }
    list->at[list->count++] = (Known){id, kind, name, {0}};
    list->changed = 1;
}

static void drop(List *list, Known *one) {
    free(one->name);
    *one = list->at[--list->count];
    list->changed = 1;
}

static void clear(List *list) {
    while (list->count) drop(list, list->at);
    free(list->at);
    *list = (List){0};
}

static void file_path(char path[4096], uint64_t id) {
    char name[64];
    snprintf(name, sizeof name, "relationships-%" PRIu64 ".txt", id);
    rustcord_path(path, name);
}

static void save(Account *user) {
    char path[4096], temporary[4100];
    List *known = &user->known;
    if (!known->changed) return;
    file_path(path, user->id);
    if (!rustcord_enabled[RELATIONSHIP_NOTIFIER]) { unlink(path), known->changed = 0; return; } // Or it would later tell old news.
    snprintf(temporary, sizeof temporary, "%s.new", path);
    FILE *file = fopen(temporary, "w");
    if (!file) return;
    for (const Known *one = known->at; one < known->at + known->count; one++) fprintf(file, "%c %" PRIu64 " %s\n", one->kind, one->id, one->name ? one->name : "");
    if (fclose(file)) unlink(temporary);
    else known->changed = rename(temporary, path);
}

static List load(uint64_t id) {
    char path[4096], *line = NULL;
    size_t size = 0;
    ssize_t len;
    List list = {0};
    file_path(path, id);
    FILE *file = fopen(path, "r");
    while (file && (len = getline(&line, &size, file)) > 3) {
        char *name;
        line[len - 1] = 0;
        uint64_t one = strtoull(line + 2, &name, 10);
        add(&list, *line, one, strdup(*name ? name + 1 : name));
    }
    free(line);
    if (file) fclose(file);
    return list;
}

static int is_own(uint64_t id) {
    for (size_t i = 0; i < sizeof own / sizeof *own; i++) if (own[i] == id) { own[i] = 0; return 1; }
    return 0;
}

typedef struct { uint64_t id; char *text; } News;

static void *tell_later(void *data) {
    News *news = data;
    sleep(2); // Discord can hide what you remove before it sends the request.
    pthread_mutex_lock(&lock);
    int mine = is_own(news->id);
    pthread_mutex_unlock(&lock);
    if (!mine) rustcord_notify(news->text);
    free(news->text), free(news);
    return NULL;
}

// Forgets one, and tells it unless you did it.
static void lose(List *known, Known *one, const char *before, const char *after) {
    News *news = rustcord_enabled[RELATIONSHIP_NOTIFIER] ? malloc(sizeof *news) : NULL;
    pthread_t thread;
    if (news) {
        news->id = one->id;
        if (asprintf(&news->text, "%s%s%s", before, one->name ? one->name : one->kind == SERVER || one->kind == GROUP ? "without a name" : "Someone", after) < 0) free(news);
        else if (pthread_create(&thread, NULL, tell_later, news)) free(news->text), free(news);
        else pthread_detach(thread);
    }
    drop(known, one);
}

// Everything, when Discord connects.
static void ready(Span json) {
    Span users = get(json, "users"), friends = get(json, "relationships"), servers = get(json, "guilds"), groups = get(json, "private_channels"), one;
    uint64_t id = number(get(get(json, "user"), "id"));
    List now = {0};
    if (!id || !is_array(friends) || !is_array(servers) || !is_array(groups)) return;
    Account *user = account(id);
    if (!user) {
        user = account(0);
        if (!user) return;
        user->id = id;
        if (rustcord_enabled[RELATIONSHIP_NOTIFIER]) user->known = load(id);
    }
    List *known = &user->known;
    for (Span rest = friends; (one = next(&rest)).at;) {
        Span type = get(one, "type");
        if (type.len == 1 && (*type.at == '1' || *type.at == '3')) add(&now, *type.at == '1' ? FRIEND : REQUEST, number(get(one, "id")), user_name(get(one, "user")));
    }
    for (Span rest = groups; (one = next(&rest)).at;) {
        Span type = get(one, "type");
        if (type.len != 1 || *type.at != '3') continue;
        add(&now, GROUP, number(get(one, "id")), decoded(get(one, "name")));
        Known *group = find(&now, number(get(one, "id")));
        if (group && !group->name) group->people = get(one, "recipient_ids");
    }
    for (Span rest = users; (one = next(&rest)).at;) {
        Span text = get(one, "id");
        Known *user = find(&now, number(text));
        if (user && !user->name) user->name = user_name(one);
        for (Known *group = now.at; is_string(text) && group < now.at + now.count; group++)
            if (group->people.at && memmem(group->people.at, group->people.len, text.at, text.len)) add_person(&group->name, one);
    }
    for (Span rest = servers; (one = next(&rest)).at;) {
        Span name = get(get(one, "properties"), "name");
        add(&now, SERVER, number(get(one, "id")), decoded(name.at ? name : get(one, "name")));
    }
    char *text = NULL;
    size_t len;
    FILE *out = open_memstream(&text, &len);
    for (Known *old = known->at; out && old < known->at + known->count; old++) {
        Known *same = find(&now, old->id);
        if (same && !same->name) same->name = old->name, old->name = NULL; // Discord does not always repeat it.
        if (same || is_own(old->id) || old->kind == REQUEST) continue;
        if (ftell(out)) fputc('\n', out);
        if (old->kind == FRIEND) fprintf(out, "You are no longer friends with %s.", old->name ? old->name : "someone");
        else fprintf(out, "You are no longer in the %s %s.", old->kind == SERVER ? "server" : "group", old->name ? old->name : "without a name");
    }
    if (out && !fclose(out) && *text && rustcord_enabled[RELATIONSHIP_NOTIFIER]) rustcord_notify(text);
    free(text);
    clear(known);
    *known = now;
    known->changed = 1;
    save(user);
}

uint64_t *rustcord_servers(uint64_t id, size_t *count) {
    pthread_mutex_lock(&lock);
    const Account *user = id ? account(id) : NULL;
    const List known = user ? user->known : (List){0};
    uint64_t *ids = known.count ? malloc(known.count * sizeof *ids) : NULL;
    *count = 0;
    for (const Known *one = known.at; ids && one < known.at + known.count; one++) if (one->kind == SERVER) ids[(*count)++] = one->id;
    pthread_mutex_unlock(&lock);
    return ids;
}

static void *read_ready(void *out, Source *source) {
    pthread_mutex_lock(&lock);
    ready(source->json);
    pthread_mutex_unlock(&lock);
    return ((void *(*)(void *, Source *))functions[0].original)(out, source);
}

// Remembers what you remove yourself: a friend, a server or a group is the last number of the address.
static void *send_request(void *out, Request *request, void *context) {
    if (!((const char *)request)[started] && request->method == DELETE) {
        const char *query = memchr(request->url, '?', request->len), *end = query ? query : request->url + request->len, *p = end;
        uint64_t id = 0, unit = 1;
        while (p > request->url && p[-1] >= '0' && p[-1] <= '9') id += (*--p - '0') * unit, unit *= 10;
        pthread_mutex_lock(&lock);
        if (id) own[next_own++ % (sizeof own / sizeof *own)] = id;
        pthread_mutex_unlock(&lock);
    }
    return ((void *(*)(void *, Request *, void *))functions[1].original)(out, request, context);
}

static void relationship_changed(List *known, Span json) {
    Span type = get(json, "type"), user = get(json, "user");
    uint64_t id = number(get(json, "id"));
    Known *old = find(known, id);
    if (type.len == 1 && (*type.at == '1' || *type.at == '3')) add(known, *type.at == '1' ? FRIEND : REQUEST, id, user_name(user));
    else if (old) drop(known, old); // Blocked, for example.
}

static void relationship_removed(List *known, Span json) {
    Known *old = find(known, number(get(json, "id")));
    if (old) lose(known, old, "", old->kind == FRIEND ? " removed you from their friends." : " took back their friend request.");
}

static void server_changed(List *known, Span json) {
    Span name = get(get(json, "properties"), "name");
    uint64_t id = number(get(json, "id"));
    if (!is_string(get(json, "joined_at")) && !find(known, id)) return; // You only look at it.
    add(known, SERVER, id, decoded(name.at ? name : get(json, "name")));
}

static void server_removed(List *known, Span json) {
    Known *old = find(known, number(get(json, "id")));
    if (old && get(json, "unavailable").len != 4) lose(known, old, "You were removed from the server ", "."); // True is only a problem of Discord.
}

static void channel_changed(List *known, Span json) {
    Span type = get(json, "type"), people = get(json, "recipients"), one;
    char *name = decoded(get(json, "name"));
    if (type.len != 1 || *type.at != '3') { free(name); return; }
    if (!name || !*name) while ((one = next(&people)).at) add_person(&name, one);
    add(known, GROUP, number(get(json, "id")), name);
}

static void channel_removed(List *known, Span json) {
    Known *old = find(known, number(get(json, "id")));
    if (old) lose(known, old, "You were removed from the group ", ".");
}

static struct { const char *name; void (*handle)(List *known, Span json); EventHandler original; } events[] = {
    {"RELATIONSHIP_ADD", relationship_changed, NULL}, {"RELATIONSHIP_REMOVE", relationship_removed, NULL},
    {"GUILD_CREATE", server_changed, NULL}, {"GUILD_UPDATE", server_changed, NULL}, {"GUILD_DELETE", server_removed, NULL},
    {"CHANNEL_CREATE", channel_changed, NULL}, {"CHANNEL_UPDATE", channel_changed, NULL}, {"CHANNEL_DELETE", channel_removed, NULL},
};
#define EVENTS (sizeof events / sizeof *events)

static const char plugins[] = "RelationshipNotifier and ReadAllNotifications"; // The other one needs the servers.
static int is_lost;

static void *on_event(void *out, void *state, Event *event, void *extra) {
    size_t i = 0;
    while (i < EVENTS - 1 && (strlen(events[i].name) != event->name_len || memcmp(events[i].name, event->name, event->name_len))) i++;
    uint64_t id = rustcord_user(state);
    pthread_mutex_lock(&lock);
    Account *user = id ? account(id) : NULL;
    if (user) {
        events[i].handle(&user->known, (Span){event->json, event->json_len});
        save(user);
    } else if (!is_lost) is_lost = 1, rustcord_missing(plugins, "the account of an event");
    pthread_mutex_unlock(&lock);
    return events[i].original(out, state, event, extra);
}

void rustcord_start_relationship_notifier(void) {
    if (rustcord_find(plugins, functions, 2)) return;
    started = rustcord_number(&functions[1], "0f b6 86");
    if (!started) { rustcord_missing(plugins, "what is done of a request"); return; }
    for (size_t i = 0; i < EVENTS; i++)
        if (!(events[i].original = rustcord_on(events[i].name, on_event))) { rustcord_missing(plugins, events[i].name); return; }
    rustcord_replace(functions, 2);
}
