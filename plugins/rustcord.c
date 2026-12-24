// Starts the plugins in Discord, and finds and hooks its functions for them.
#define _GNU_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "platform.h"

typedef struct { unsigned char bytes[256], known[256]; int len; } Code;
typedef struct { Code codes[2]; int matches, copy, copies; } Wanted; // The second code is often empty.

static char broken[256]; // The plugins that miss a function.

static Code parse(const char *text) {
    Code code = {0};
    for (; text[0] && text[0] != '|' && text[1] && code.len < 256; text += text[2] == ' ' ? 3 : 2, code.len++) {
        code.known[code.len] = text[0] == '?' ? 0 : 0xff;
        code.bytes[code.len] = text[0] == '?' ? 0 : strtoul((char[]){text[0], text[1], 0}, NULL, 16);
    }
    return code;
}

static Wanted parse_all(const char *text) {
    const char *other = strchr(text, '|');
    return (Wanted){.codes = {parse(text), parse(other ? other + 1 : "")}};
}

// Returns the length of the one that is there.
static int is_code(const unsigned char *at, const unsigned char *end, const Wanted *wanted) {
    for (const Code *code = wanted->codes; code < wanted->codes + 2; code++) {
        int i = 0;
        if (end - at < code->len) continue;
        while (i < code->len && (at[i] & code->known[i]) == code->bytes[i]) i++;
        if (i == code->len) return i;
    }
    return 0;
}

// Only looks where functions start.
__attribute__((no_sanitize("address")))
static void find(Function *functions, Wanted *wanted, int count) {
    const Program *program = rustcord_program();
    for (const Part *part = program->parts; part < program->parts + program->count; part++) {
        const unsigned char *start = (const unsigned char *)part->start, *end = (const unsigned char *)part->end;
        for (size_t i = 0; part->is_code && i < program->functions; i++) {
            const unsigned char *at = rustcord_function(i);
            if (at < start || at >= end) continue;
            for (int n = 0; n < count; n++)
                if (is_code(at, end, &wanted[n]) && wanted[n].matches++ == wanted[n].copy) functions[n].original = (void *)at;
        }
    }
}

void rustcord_missing(const char *plugin, const char *name) {
    fprintf(stderr, "RustCord: %s: \"%s\" not found\n", plugin, name);
    if (!strstr(broken, plugin)) snprintf(broken + strlen(broken), sizeof broken - strlen(broken), "%s%s", *broken ? ", " : "", plugin);
}

int rustcord_find(const char *plugin, Function *functions, int count) {
    Wanted wanted[count];
    int missing = 0;
    for (int n = 0; n < count; n++) {
        wanted[n] = parse_all(functions[n].code), functions[n].original = NULL;
        for (int i = 0; i < count; i++) if (!strcmp(functions[i].code, functions[n].code)) wanted[n].copies++, wanted[n].copy += i < n;
    }
    find(functions, wanted, count);
    for (int n = 0; n < count; n++) {
        if (wanted[n].matches && wanted[n].matches <= wanted[n].copies) continue;
        functions[n].original = NULL; // Calling the wrong one would crash.
        if (!functions[n].name) continue;
        rustcord_missing(plugin, functions[n].name);
        missing++;
    }
    return missing;
}

void rustcord_hook(const char *plugin, Function *functions, int count) {
    if (!rustcord_find(plugin, functions, count)) rustcord_replace(functions, count);
}

__attribute__((no_sanitize("address")))
int rustcord_number(const Function *function, const char *code) {
    const Wanted wanted = parse_all(code);
    const unsigned char *at = function->original;
    for (int i = 0, len, number; at && i < 0x200; i++)
        if ((len = is_code(at + i, at + i + 256, &wanted))) return memcpy(&number, at + i + len, sizeof number), number;
    return 0;
}

__attribute__((no_sanitize("address")))
void *rustcord_search(const void *previous, const void *bytes, size_t len) {
    const Program *program = rustcord_program();
    char *found = NULL;
    for (const Part *part = program->parts; part < program->parts + program->count && !found; part++) {
        const char *at = part->start;
        if (part->is_code || (const char *)previous >= part->end) continue;
        if ((const char *)previous >= at) at = (const char *)previous + 1;
        found = memmem(at, part->end - at, bytes, len);
    }
    return found;
}

// Two of Discord's tables: its events, found by four that follow each other, and its icons, found by the first two.
typedef struct { const char *name; size_t len; EventHandler handler; } Entry;
typedef struct { const char *name; size_t len; uint64_t drawing[8]; } Icon;
static Entry *events;
enum { NEAR_EVENTS = 1 << 20 };
static const Icon *icons;

static const Part *part_of(const void *at) {
    const Program *program = rustcord_program();
    for (const Part *part = program->parts; part < program->parts + program->count; part++) if ((char *)at >= part->start && (char *)at < part->end) return part;
    return NULL;
}

static int is_text(const char *text, size_t len) {
    const Part *part = len && len < 64 ? part_of(text) : NULL;
    return part && len <= (size_t)(part->end - text);
}

__attribute__((no_sanitize("address")))
static int is_named(const char *text, size_t len, const char *name) { return len == strlen(name) && is_text(text, len) && !memcmp(text, name, len); }

__attribute__((no_sanitize("address")))
static void find_tables(void) {
    static const char *const names[] = {"MESSAGE_CREATE", "MESSAGE_DELETE", "MESSAGE_DELETE_BULK", "MESSAGE_UPDATE"};
    static int is_done;
    const Program *program = rustcord_program();
    if (is_done++) return;
    for (const Part *part = program->parts; part < program->parts + program->count; part++) {
        uintptr_t at = ((uintptr_t)part->start + 7) & ~(uintptr_t)7;
        for (; part->has_pointers && at + 2 * sizeof(Icon) <= (uintptr_t)part->end && (!events || !icons); at += 8) {
            Entry *entry = (Entry *)at;
            const Icon *icon = (const Icon *)at;
            int same = 0;
            while (same < 4 && is_named(entry[same].name, entry[same].len, names[same])) same++;
            if (same == 4) events = entry;
            if (is_named(icon[0].name, icon[0].len, "A") && is_named(icon[1].name, icon[1].len, "Accessibility")) icons = icon;
        }
    }
}

__attribute__((no_sanitize("address")))
int rustcord_icon(const char *name) {
    find_tables();
    for (int i = 0; icons && i < NO_ICON && is_text(icons[i].name, icons[i].len); i++) if (is_named(icons[i].name, icons[i].len, name)) return i;
    return NO_ICON;
}

// Discord can have the same events in several tables that are close to each other: all of them change.
__attribute__((no_sanitize("address")))
EventHandler rustcord_on(const char *event, EventHandler handler) {
    static EventHandler ours[64];
    static int count;
    EventHandler before = NULL;
    find_tables();
    const Part *part = part_of(events);
    if (!part || count == sizeof ours / sizeof *ours) return NULL;
    const char *start = part->start + ((char *)events - part->start) % 8, *end = part->end - sizeof(Entry);
    if ((char *)events - start > NEAR_EVENTS) start = (char *)events - NEAR_EVENTS;
    if (end - (char *)events > NEAR_EVENTS) end = (char *)events + NEAR_EVENTS;
    for (const char *at = start; at <= end; at += 8) {
        Entry *entry = (Entry *)at;
        if (!is_named(entry->name, entry->len, event) || (before && entry->handler != before)) continue;
        const Part *code = part_of((void *)entry->handler);
        int is_ours = 0;
        for (int i = 0; i < count; i++) is_ours |= entry->handler == ours[i];
        if (!is_ours && (!code || !code->is_code)) continue; // Another kind of list.
        before = entry->handler;
        rustcord_write(&entry->handler, &handler, sizeof handler);
    }
    if (before) ours[count++] = handler;
    return before;
}

char rustcord_starting[4096];

static void *start_lasted(void *unused) {
    sleep(10);
    unlink(rustcord_starting);
    return unused;
}

// An update of Discord could make RustCord crash it. After two crashes in a row just after it started, it starts once without RustCord.
static int is_safe(void) {
    pthread_t thread;
    rustcord_path(rustcord_starting, "starting");
    FILE *file = fopen(rustcord_starting, "a");
    if (!file) return 1;
    fseek(file, 0, SEEK_END);
    int safe = ftell(file) < 2;
    if (safe) fputc('.', file);
    fclose(file);
    if (!safe) unlink(rustcord_starting);
    else if (!pthread_create(&thread, NULL, start_lasted, NULL)) pthread_detach(thread);
    return safe;
}

void rustcord_start(void) {
    char text[400];
    int safe = is_safe();
    if (safe) rustcord_start_settings();
    if (!safe) { rustcord_notify("Discord crashed twice just after it started, so RustCord is off this time. If this happens again, update RustCord."), rustcord_start_updates(); return; }
    rustcord_start_updates();
    rustcord_start_whats_new();
    rustcord_start_custom_css();
    rustcord_start_block_analytics();
    rustcord_start_badges();
    rustcord_start_message_logger();
    rustcord_start_silent_typing();
    rustcord_start_no_reply_mention();
    rustcord_start_clear_urls();
    rustcord_start_anonymise_file_names();
    rustcord_start_platform_viewer();
    rustcord_start_relationship_notifier();
    rustcord_start_call_timer();
    rustcord_start_read_all_notifications();
    rustcord_start_no_f1();
    rustcord_start_client();
    rustcord_start_new_sessions();
    if (!*broken) { fputs("RustCord: ready\n", stderr); return; }
    snprintf(text, sizeof text, "Discord changed. These do not fully work until RustCord is updated: %s.", broken);
    rustcord_notify(text);
}
