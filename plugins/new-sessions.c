// Tells you when a new device logs in to your account. Discord shows your devices in its settings, each with a
// code: the ones that you already have are kept in a file, to also tell what happened while Discord was closed.
#define _GNU_SOURCE
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "json.h"
#include "rustcord.h"

enum { OFTEN = 60, RARELY = 15 * 60 }; // Seconds between two looks, when Discord tells that a device came or left, and when it does not.
typedef struct {
    uint64_t user;
    char *name, *own; // The code of this device.
    char *known; // The codes, each on a line, after an empty one. NULL before the file is read.
    int is_first, is_changed; // There is no file yet, and there is something to write to it.
    int has_news; // Discord told that a device came or left.
    time_t asked;
} Account;
static Account accounts[16];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static EventHandler original;

static Account *account(uint64_t user) {
    for (size_t i = 0; i < sizeof accounts / sizeof *accounts; i++) if (accounts[i].user == user) return &accounts[i];
    return NULL;
}

static int has(const char *codes, const char *code) {
    size_t len = strlen(code);
    for (const char *at = codes; (at = strstr(at, code)); at += len) if (at > codes && at[-1] == '\n' && at[len] == '\n') return 1;
    return 0;
}

static void file_path(char path[4096], uint64_t user) {
    char name[64];
    snprintf(name, sizeof name, "sessions-%" PRIu64 ".txt", user);
    rustcord_path(path, name);
}

static void load(Account *user) {
    char path[4096];
    size_t len;
    user->known = calloc(1, 65536);
    if (!user->known) return;
    file_path(path, user->user);
    FILE *file = fopen(path, "r");
    user->is_first = !file;
    *user->known = '\n';
    if (!file) return;
    len = fread(user->known + 1, 1, 65534, file);
    user->known[1 + len] = 0;
    fclose(file);
}

static void save(Account *user) {
    char path[4096], temporary[4100];
    file_path(path, user->user);
    snprintf(temporary, sizeof temporary, "%s.new", path);
    FILE *file = fopen(temporary, "w");
    if (!file) return;
    fputs(user->known + 1, file);
    if (fclose(file)) unlink(temporary);
    else user->is_changed = rename(temporary, path);
}

// "Discord iOS on iOS, Lyon, France"
static void tell_user(const Account *user, Span device) {
    char *program = read_line(get(device, "platform")), *system = read_line(get(device, "os")), *place = read_line(get(device, "location")), *text;
    char *first = place ? strchr(place, ',') : NULL, *last = place ? strrchr(place, ',') : NULL;
    int count = 0;
    if (first != last) memmove(first, last, strlen(last) + 1); // Without the region, which is often long.
    for (size_t i = 0; i < sizeof accounts / sizeof *accounts; i++) count += !!accounts[i].user;
    if (asprintf(&text, "New login%s%s: %s%s%s%s%s", count > 1 && user->name ? " to " : "", count > 1 && user->name ? user->name : "", program && *program ? program : "unknown device",
        system && *system ? " on " : "", system ? system : "", place && *place ? ", " : "", place ? place : "") >= 0) rustcord_show(0, "LaptopPhone", text), free(text);
    free(program), free(system), free(place);
}

static void compare(Account *user, Span sessions) {
    char *now = NULL;
    size_t len;
    int count = 0;
    Span one;
    if (!user->known) return;
    FILE *out = open_memstream(&now, &len);
    if (!out) return;
    fprintf(out, "\n%s\n", user->own);
    while ((one = next_object(&sessions)).at) {
        char *code = read_line(get(one, "id_hash"));
        if (code && *code && strcmp(code, user->own)) {
            fprintf(out, "%s\n", code);
            if (!user->is_first && !has(user->known, code)) tell_user(user, get(one, "client_info"));
        }
        count += code && *code;
        free(code);
    }
    if (fclose(out) || !count) { free(now); return; }
    user->is_changed |= user->is_first || strcmp(now, user->known);
    user->is_first = 0;
    free(user->known);
    user->known = now;
}

static void answered(const Answer *answer, void *data) {
    pthread_mutex_lock(&lock);
    Account *user = account((uintptr_t)data);
    if (user && answer->status == 200) compare(user, get((Span){answer->json, answer->len}, "user_sessions"));
    pthread_mutex_unlock(&lock);
}

static int is_due(const Account *user, time_t now) { return now >= user->asked + (user->has_news ? OFTEN : RARELY); }

void rustcord_check_sessions(void *app) {
    static time_t last;
    time_t now = time(NULL);
    if (now == last) return;
    if (pthread_mutex_trylock(&lock)) return; // This is the thread of the window.
    last = now;
    int is_time = 0;
    for (Account *user = accounts; user < accounts + sizeof accounts / sizeof *accounts && user->user; user++) {
        char path[4096];
        if (!rustcord_enabled[NEW_SESSIONS]) { // The file goes too, or it would later tell old news.
            if (user->known || user->asked) file_path(path, user->user), unlink(path);
            free(user->known);
            user->known = NULL, user->asked = 0, user->is_changed = 0;
            continue;
        }
        if (user->is_changed && !rustcord_is_showing()) save(user); // Not before you saw it.
        is_time |= is_due(user, now);
    }
    Client clients[16];
    for (int i = 0, count = is_time ? rustcord_clients(app, clients) : 0; i < count; i++) {
        Account *user = account(clients[i].user);
        if (!user || !is_due(user, now)) continue;
        if (!user->known) load(user);
        user->asked = now, user->has_news = 0;
        rustcord_request(&clients[i], GET, "/auth/sessions", NULL, answered, (void *)(uintptr_t)user->user);
    }
    pthread_mutex_unlock(&lock);
}

void rustcord_know_session(const char *ready, size_t len) {
    Span json = {ready, len}, me = get(json, "user"), id = get(me, "id");
    char *own = read_line(get(json, "auth_session_id_hash"));
    uint64_t number = is_string(id) ? strtoull(id.at + 1, NULL, 10) : 0;
    pthread_mutex_lock(&lock);
    Account *user = own && *own && number ? account(number) : NULL;
    if (own && *own && number && !user) user = account(0);
    if (user) {
        char *name = read_line(get(me, "global_name"));
        if (!name || !*name) free(name), name = read_line(get(me, "username"));
        free(user->name), free(user->own);
        user->user = number, user->name = name, user->own = own, user->asked = 0;
    } else free(own);
    pthread_mutex_unlock(&lock);
}

static void *devices_changed(void *out, void *state, Event *event, void *extra) {
    pthread_mutex_lock(&lock);
    Account *user = account(rustcord_user(state));
    if (user) user->has_news = 1;
    pthread_mutex_unlock(&lock);
    return original(out, state, event, extra);
}

void rustcord_start_new_sessions(void) {
    original = rustcord_on("SESSIONS_REPLACE", devices_changed);
    if (!original) rustcord_missing("NewSessions", "SESSIONS_REPLACE");
}
