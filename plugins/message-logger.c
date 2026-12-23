// Keeps deleted messages in red and the old versions of edited ones in gray. Deletions are turned
// into edits whose text holds marks, and lines drawn with a mark change color.
#define _GNU_SOURCE
#include <ctype.h>
#include <inttypes.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "rustcord.h"

// Unusual spaces, because Phoenix removes invisible characters.
#ifndef RED_MARK
#define RED_MARK "\xe2\x80\x86\xe2\x80\x86" // U+2006, U+2006
#endif
#define GRAY_MARK "\xe2\x80\x86\xe2\x80\x85" // U+2006, U+2005
#define MAX_HISTORY 4000

typedef struct { const char *name; size_t name_len; const char *json; size_t json_len; } Event;
typedef void *(*Handler)(void *out, void *state, Event *event, void *extra);
typedef struct { const char *at; size_t len; } Span;

static Handler on_update, on_delete, on_delete_bulk;
static _Thread_local int rewriting; // Phoenix parses our own edits too: they must not be remembered.
static _Thread_local enum { RECEIVED, EDIT, DELETE } sending; // Set by our buttons.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// Contents are raw JSON strings, without quotes. Messages can share a slot, the last one wins.
static struct Message {
    uint64_t id, channel, guild;
    char *content, *history; // NULL if unknown.
    int deleted, plain; // Plain if the highlight of the deletion is off.
} cache[65536];

static const char *skip_string(const char *p, const char *end) {
    for (p++; p < end && *p != '"'; p++) if (*p == '\\') p++;
    return p + 1;
}

// Goes past the end if the value is cut short.
static const char *skip_value(const char *p, const char *end) {
    int depth = 0;
    while (p < end) {
        if (*p == '"') p = skip_string(p, end);
        else if (*p == '{' || *p == '[') depth++, p++;
        else if (*p == '}' || *p == ']') { if (!depth) return p; depth--, p++; }
        else if (!depth && strchr(", \t\r\n", *p)) return p;
        else { p++; continue; }
        if (!depth) return p;
    }
    return depth ? end + 1 : p;
}

static const char *skip_space(const char *p, const char *end) {
    while (p < end && *p && strchr(" \t\r\n", *p)) p++;
    return p;
}

static Span get(Span json, const char *key) {
    const char *p = skip_space(json.at, json.at + json.len), *end = json.at + json.len;
    size_t key_len = strlen(key);
    if (p >= end || *p != '{') return (Span){0};
    for (p++;;) {
        while (p < end && *p && strchr(", \t\r\n", *p)) p++;
        if (p >= end || *p != '"') return (Span){0};
        const char *name = p;
        p = skip_space(skip_string(p, end), end);
        if (p >= end || *p != ':') return (Span){0};
        int match = (size_t)(p - name) > key_len + 1 && !memcmp(name + 1, key, key_len) && name[key_len + 1] == '"';
        const char *value = skip_space(p + 1, end);
        p = skip_value(value, end);
        if (p > end) return (Span){0};
        if (match) return (Span){value, p - value};
    }
}

static int is_string(Span span) { return span.len >= 2 && *span.at == '"'; }

static uint64_t number(Span id) { return is_string(id) ? strtoull(id.at + 1, NULL, 10) : 0; }

static size_t slot(uint64_t id) { return (id >> 22) % (sizeof cache / sizeof *cache); }

static char *unquoted(Span string) { return strndup(string.at + 1, string.len - 2); }

static struct Message *claim(uint64_t id) {
    struct Message *message = &cache[slot(id)];
    if (message->id != id) {
        free(message->history);
        free(message->content);
        *message = (struct Message){.id = id};
    }
    return message;
}

static void store(uint64_t id, char *content) {
    struct Message *message = claim(id);
    free(message->content);
    message->content = content;
}

static void remember(Span json) {
    uint64_t id = number(get(json, "id"));
    Span content = get(json, "content");
    if (!id || !is_string(content)) return;
    pthread_mutex_lock(&lock);
    store(id, unquoted(content));
    pthread_mutex_unlock(&lock);
}

// Emojis and mentions can split a line into several texts, so marks also replace the spaces after
// plain words. Other spaces stay, or links and markdown would break.
static void write_marked(FILE *out, const char *p, const char *mark) {
    while (*p) {
        size_t line = 0;
        while (p[line] && strncmp(p + line, "\\n", 2)) line += p[line] == '\\' && p[line + 1] ? 2 : 1;
        int fence = !strncmp(p, "```", 3);
        for (size_t i = 0; i < line;) {
            size_t word = strcspn(p + i, " ");
            if (word > line - i) word = line - i;
            int letters = 0, special = fence;
            for (size_t j = 0; j < word; j++) {
                unsigned char c = p[i + j];
                if (strchr("<>:/@`[]()\\|_*~", c)) special = 1;
                if (isalpha(c) || c >= 0x80) letters = 1;
            }
            fwrite(p + i, 1, word, out);
            i += word;
            if (i < line) fputs(letters && !special ? mark : " ", out), i++;
        }
        if (line && !fence) fprintf(out, " %s", mark);
        p += line;
        if (*p) fputs("\\n", out), p += 2;
    }
}

static void write_ids(FILE *out, const struct Message *message) {
    fprintf(out, "{\"id\":\"%" PRIu64 "\",\"channel_id\":\"%" PRIu64 "\"", message->id, message->channel);
    if (message->guild) fprintf(out, ",\"guild_id\":\"%" PRIu64 "\"", message->guild);
}

static char *build_update(const struct Message *message, size_t *len) {
    char *json = NULL;
    FILE *out = open_memstream(&json, len);
    if (!out) return NULL;
    write_ids(out, message);
    if (message->content) {
        fputs(",\"content\":\"", out);
        if (message->history) fputs(message->history, out);
        if (!message->deleted || message->plain) fputs(message->content, out);
        else write_marked(out, *message->content ? message->content : "Message deleted", RED_MARK);
        fputc('"', out);
    } else {
        // Setting a text would erase the real one, so add an embed.
        fputs(",\"embeds\":[{\"type\":\"rich\",\"color\":15548997,\"description\":\"Message deleted\"}]", out);
    }
    fputc('}', out);
    return fclose(out) ? NULL : json;
}

static char *build_deletion(Span id, Span channel, Span guild, size_t *len) {
    if (!number(id) || !number(channel)) return NULL;
    pthread_mutex_lock(&lock);
    struct Message *message = claim(number(id));
    message->channel = number(channel);
    message->guild = number(guild);
    message->deleted = 1;
    message->plain = 0;
    char *json = build_update(message, len);
    pthread_mutex_unlock(&lock);
    return json;
}

// Own messages must not be changed: editing one would send its history to everyone.
static int is_own(Span author) {
    Span id = get(author, "id");
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char path[4096], accounts[65536];
    if (!is_string(id)) return 1;
    if (config && *config) snprintf(path, sizeof path, "%s/discord/phoenix/accounts.json", config);
    else snprintf(path, sizeof path, "%s/.config/discord/phoenix/accounts.json", home ? home : "");
    FILE *file = fopen(path, "r");
    if (!file) return 1;
    size_t len = fread(accounts, 1, sizeof accounts, file);
    fclose(file);
    return len < 3 || len == sizeof accounts || memmem(accounts, len, id.at, id.len);
}

static char *build_edit(Span json, size_t *len) {
    uint64_t id = number(get(json, "id"));
    Span content = get(json, "content"), author = get(json, "author"), bot = get(author, "bot");
    if (!id || !is_string(content)) return NULL;
    int skip = is_own(author) || (bot.len == 4 && !memcmp(bot.at, "true", 4)); // Bots edit too often.
    char *text = unquoted(content), *result = NULL;
    pthread_mutex_lock(&lock);
    size_t i = slot(id);
    if (!skip && cache[i].id == id && cache[i].content && *cache[i].content && is_string(get(json, "edited_timestamp")) && strcmp(cache[i].content, text)) {
        char *history = NULL;
        size_t size;
        FILE *out = open_memstream(&history, &size);
        if (out) {
            if (cache[i].history && strlen(cache[i].history) < MAX_HISTORY) fputs(cache[i].history, out);
            write_marked(out, cache[i].content, GRAY_MARK);
            fputs("(edited)" GRAY_MARK "\\n", out);
            fclose(out);
            free(cache[i].history);
            cache[i].history = history;
            cache[i].channel = number(get(json, "channel_id"));
            cache[i].guild = number(get(json, "guild_id"));
        }
    }
    store(id, text);
    if (!skip && cache[i].history) {
        FILE *out = open_memstream(&result, len);
        if (out) {
            size_t before = content.at + 1 - json.at;
            fwrite(json.at, 1, before, out);
            fputs(cache[i].history, out);
            fwrite(json.at + before, 1, json.len - before, out);
            if (fclose(out)) result = NULL;
        }
    }
    pthread_mutex_unlock(&lock);
    return result;
}

// The JSON is never freed: Phoenix may still point into it.
static void *update_with(void *out, void *state, Event *event, void *extra, const char *json, size_t len) {
    Event saved = *event;
    *event = (Event){"MESSAGE_UPDATE", 14, json, len};
    rewriting++;
    void *result = on_update(out, state, event, extra);
    rewriting--;
    *event = saved;
    return result;
}

static void *update_hook(void *out, void *state, Event *event, void *extra) {
    if (!rustcord_enabled[MESSAGE_LOGGER]) return on_update(out, state, event, extra);
    size_t len;
    char *json = build_edit((Span){event->json, event->json_len}, &len);
    return update_with(out, state, event, extra, json ? json : event->json, json ? len : event->json_len);
}

static void *delete_hook(void *out, void *state, Event *event, void *extra) {
    if (sending == DELETE) return on_delete(out, state, event, extra);
    if (sending == EDIT) return update_with(out, state, event, extra, event->json, event->json_len);
    if (!rustcord_enabled[MESSAGE_LOGGER]) return on_delete(out, state, event, extra);
    Span json = {event->json, event->json_len};
    size_t len;
    char *edit = build_deletion(get(json, "id"), get(json, "channel_id"), get(json, "guild_id"), &len);
    return update_with(out, state, event, extra, edit ? edit : json.at, edit ? len : json.len);
}

static void *bulk_hook(void *out, void *state, Event *event, void *extra) {
    if (!rustcord_enabled[MESSAGE_LOGGER]) return on_delete_bulk(out, state, event, extra);
    Span json = {event->json, event->json_len}, ids = get(json, "ids");
    const char *end = ids.at + ids.len, *previous = NULL;
    size_t len = 0, previous_len = 0;
    for (const char *p = ids.at; ids.len && p < end;) {
        if (*p != '"') { p++; continue; }
        const char *next = skip_string(p, end);
        if (next > end) break;
        char *edit = build_deletion((Span){p, next - p}, get(json, "channel_id"), get(json, "guild_id"), &len);
        p = next;
        if (!edit) continue;
        // Only the last result is returned. The others are at most 96 bytes.
        void *unused = previous ? calloc(1, 512) : NULL;
        if (unused) update_with(unused, state, event, extra, previous, previous_len);
        previous = edit;
        previous_len = len;
    }
    return update_with(out, state, event, extra, previous ? previous : json.at, previous ? previous_len : json.len);
}

// gpui's TextRun, with an HSLA color.
typedef struct { float color[4]; char font[48]; size_t len; char rest[72]; } Run;
_Static_assert(sizeof(Run) == 144, "gpui's TextRun is 144 bytes");

static void *parse_hook(void *out, const char *json, size_t len, void *a, void *b, void *c);
typedef struct { double a, b; } Size;
static Size text_layout(char *element, size_t a, size_t b, size_t c, size_t d, size_t e, double f, double g);
static void *paint_image(char *window, const float *bounds, void *a, void *b, void *image, size_t frame, int grayscale);
static void remove_hook(size_t a, size_t b, size_t c, size_t d, size_t e, size_t f);
typedef struct { size_t capacity; char *items; size_t len; } Vec; // Rust's.
static Vec *message_menu(Vec *out, const uint64_t *view, void *target, char *global, void *a, void *b, float width);
static Vec *channel_menu(Vec *out, uint64_t channel, const char *a, size_t b, void *window, void *context);
static Vec *dm_menu(Vec *out, uint64_t channel, size_t flag, void *context);
static Vec *conversation_menu(Vec *out, void *items, size_t count, const uint64_t *view, void *context, void *(**functions)(void *));
extern char rustcord_shape_text[], rustcord_shape_line[]; // In assembly, below.

enum { SHAPE_TEXT, SHAPE_LINE, TEXT_LAYOUT, PARSE, PAINT_IMAGE, REMOVE, MESSAGE_MENU, CHANNEL_MENU, DM_MENU, CONVERSATION_MENU, NEW_ITEM, GROW, GLOBAL, LOOKUP, DISPATCH, LOCK, COMMIT, NOTIFY, FUNCTIONS };
// The menus and the layout start with 17 bytes that can be moved: six pushes, then the stack pointer.
__attribute__((visibility("hidden"))) Function rustcord_functions[FUNCTIONS] = {
    [SHAPE_TEXT] = {"shape a text",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 f7 48 89 bc 24 f0 00 00 00 0f 28 94 24 c0 02 00 00 "
        "f3 0f 11 84 24 8c 00 00 00", rustcord_shape_text, 0, NULL},
    [SHAPE_LINE] = {"shape a line",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? f3 0f 11 4c 24 1c 44 89 4c 24 18 48 89 4c 24 20 f3 0f 11 "
        "44 24 14", rustcord_shape_line, 0, NULL},
    [TEXT_LAYOUT] = {"lay out a text",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 c7 04 24 00 00 00 00 48 81 ec ?? ?? ?? ?? 4c 89 cb 4c "
        "89 84 24 68 02 00 00 f3 0f 11 44 24 34 49 89 fd", text_layout, 17, NULL},
    [PARSE] = {"message from JSON",
        "41 57 41 56 53 48 81 ec ?? ?? ?? ?? 48 89 fb 48 89 74 24 20 48 89 54 24 28 0f 57 c0 0f 11 44 24 30 48 89 74 "
        "24 40 48 89 54 24 48 48 c7 44 24 08 00 00 00 00 48 c7 44 24 10 01 00 00 00 48 c7 44 24 18 00 00 00 00 c6 44 "
        "24 50 80 48 89 4c 24 60 4c 89 44 24 68 4c 89 4c 24 58 48 8d 44 24 58 48 89 04 24 48 8d bc 24 20 03 00 00 48 "
        "8d 74 24 08 ff 15 ?? ?? ?? ??", parse_hook, 0, NULL},
    [PAINT_IMAGE] = {"paint an image",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 cd 4c 89 c3 49 89 cf 49 89 d4 49 89 fe 4c 89 84 24 "
        "68 02 00 00", paint_image, 0, NULL},
    [REMOVE] = {"remove a message",
        "53 48 83 ec 20 48 89 fb ff 15 ?? ?? ?? ?? 48 b8 0e 00 00 00 00 00 00 80 48 89 04 24 48 89 e6", remove_hook, 0, NULL},
    [MESSAGE_MENU] = {"menu of a message",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 c7 04 24 00 00 00 00 48 81 ec ?? ?? ?? ?? 4c 89 c5 49 "
        "89 cc 48 89 54 24 28 48 89 74 24 30 48 89 7c 24 08", message_menu, 17, NULL},
    [CHANNEL_MENU] = {"menu of a channel",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 c7 04 24 00 00 00 00 48 81 ec ?? ?? ?? ?? 4d 89 cf 4c "
        "89 c3 49 89 cd 48 89 d5 49 89 f6", channel_menu, 17, NULL},
    [DM_MENU] = {"menu of a direct message",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 89 d5 49 89 f6 49 89 fc 48 89 b4 24 10 01 00 00 48 89 4c "
        "24 30 48 89 cf", dm_menu, 17, NULL},
    [CONVERSATION_MENU] = {"menu of a conversation",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 c7 49 89 cc 48 89 d3 49 89 f5 48 89 7c 24 28 48 c7 "
        "c5 ff ff ff ff 80 b9 ca 01 00 00 01", conversation_menu, 17, NULL},
    [NEW_ITEM] = {"new menu item",
        "48 89 f8 40 b7 ff 40 88 b8 a8 00 00 00 0f 10 06 0f 11 80 90 00 00 00 48 8b 76 10", NULL, 0, NULL},
    [GROW] = {"grow a menu",
        "50 48 8b 37 ba 01 00 00 00 b9 08 00 00 00 41 b8 20 02 00 00 ff 15 ?? ?? ?? ?? 48 83 f8 ff", NULL, 0, NULL},
    [GLOBAL] = {"get the global state",
        "55 41 56 53 48 83 ec 40 8b 6f 08 44 8b 77 0c 48 8b 1f 89 ef 44 89 f6 48 89 da ff 15 ?? ?? ?? ?? 48 85 c0 75 "
        "?? 48 8d 05 ?? ?? ?? ?? 48 8d 4c 24 10 48 89 01 48 c7 41 08 2f 00 00 00 48 8d 44 24 08 89 28", NULL, 0, NULL},
    [LOOKUP] = {"look up an event",
        "55 41 57 41 56 41 55 41 54 53 48 83 ec 48 49 89 d6 49 89 f7 48 89 fb 8b 05 ?? ?? ?? ?? 85 c0 0f 85 ?? ?? ?? "
        "??", NULL, 0, NULL},
    [DISPATCH] = {"dispatch an event",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 c7 49 89 cd 48 89 d5 49 89 f4 48 89 fb 48 8b 42 10 "
        "48 89 44 24 10", NULL, 0, NULL},
    [LOCK] = {"lock the state",
        "41 57 41 56 41 54 53 48 83 ec 18 49 89 d7 48 89 fb 4c 8b 26 49 8d 7c 24 10 ff 15 ?? ?? ?? ??", NULL, 0, NULL},
    [COMMIT] = {"commit the state",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 44 89 4c 24 74 4c 89 44 24 60 49 89 d6 48 89 74 24 68 48 "
        "89 bc 24 a8 00 00 00", NULL, 0, NULL},
    [NOTIFY] = {"notify of a change",
        "41 56 53 48 81 ec ?? ?? ?? ?? 48 89 fb 4c 8d 74 24 08 ba b0 00 00 00 4c 89 f7 ff 15 ?? ?? ?? ?? 48 89 df 4c "
        "89 f6 31 d2 e8 ?? ?? ?? ?? 48 81 c4 b8 00 00 00", NULL, 0, NULL},
};
#define ORIGINAL(n) rustcord_functions[n].original

// Also gets the messages loaded when a channel opens.
static void *parse_hook(void *out, const char *json, size_t len, void *a, void *b, void *c) {
    if (!rewriting) remember((Span){json, len});
    return ((void *(*)(void *, const char *, size_t, void *, void *, void *))ORIGINAL(PARSE))(out, json, len, a, b, c);
}

// Returns whether a color changes. Only writes if out is set.
static int color_lines(const char *data, size_t len, const Run *runs, size_t count, Run *out, size_t *written) {
    static const float red[4] = {0, 0.85f, 0.61f, 1}, gray[4] = {0.65f, 0.04f, 0.51f, 1};
    size_t at = 0, start = 0, stop = 0;
    const float *color = NULL;
    int changes = 0;
    for (size_t i = 0; i < count; i++) {
        for (size_t left = runs[i].len; left;) {
            if (at >= stop && at < len) {
                const char *newline = memchr(data + at, '\n', len - at);
                start = at;
                stop = newline ? (size_t)(newline - data) + 1 : len;
                color = memmem(data + start, stop - start, RED_MARK, strlen(RED_MARK)) ? red
                    : memmem(data + start, stop - start, GRAY_MARK, strlen(GRAY_MARK)) ? gray : NULL;
            }
            size_t size = at < stop && stop - at < left ? stop - at : left;
            if (color && memcmp(runs[i].color, color, sizeof red)) changes = 1;
            if (out) {
                Run *run = &out[(*written)++];
                *run = runs[i];
                run->len = size;
                if (color) memcpy(run->color, color, sizeof red);
            }
            at += size;
            left -= size;
        }
    }
    return changes;
}

// Also called from assembly, which reads the count from rdx.
typedef struct { const Run *runs; size_t count; } Runs;
static _Thread_local int laying_out;
__attribute__((visibility("hidden"))) Runs rustcord_runs(const unsigned char *text, const Run *runs, size_t count) {
    static _Thread_local Run *copy;
    static _Thread_local size_t capacity;
    if (laying_out) return (Runs){runs, count}; // The copy is in use, and already has the colors.
    // gpui's SharedString: inline, static or reference counted.
    const char *data = text[0] <= 0x17 ? (char *)text + 1 : *(char **)(text + 8) + (text[0] == 0x19 ? 16 : 0);
    size_t len = text[0] <= 0x17 ? text[0] : *(size_t *)(text + 16), written = 0;
    if (text[0] > 0x19) return (Runs){runs, count};
    // These functions call each other while the outer one reads the copy, but then nothing changes.
    if (!memmem(data, len, RED_MARK, strlen(RED_MARK)) && !memmem(data, len, GRAY_MARK, strlen(GRAY_MARK))) return (Runs){runs, count};
    if (!color_lines(data, len, runs, count, NULL, NULL)) return (Runs){runs, count};
    size_t needed = count + 1;
    for (size_t i = 0; i < len; i++) needed += data[i] == '\n';
    if (needed > capacity) {
        Run *bigger = realloc(copy, needed * sizeof *copy);
        if (!bigger) return (Runs){runs, count};
        copy = bigger;
        capacity = needed;
    }
    color_lines(data, len, runs, count, copy, &written);
    return (Runs){copy, written};
}

// Messages keep their text and its runs in the element.
static Size text_layout(char *element, size_t a, size_t b, size_t c, size_t d, size_t e, double f, double g) {
    Runs *runs = (Runs *)(element + 0xd0), saved = *runs;
    int outer = laying_out;
    *runs = rustcord_runs((unsigned char *)element + 0xe0, saved.runs, saved.count);
    laying_out = 1;
    Size size = ((Size (*)(char *, size_t, size_t, size_t, size_t, size_t, double, double))ORIGINAL(TEXT_LAYOUT))(element, a, b, c, d, e, f, g);
    laying_out = outer;
    *runs = saved;
    return size;
}

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
#define ITEM_SIZE 0x220

enum { TOGGLE, CLEAR, CLEAR_CHANNEL };
typedef struct { size_t strong, weak, action; uint64_t id; } Click; // An Rc<dyn Fn>.
static void *app; // Phoenix's shared state.

// Sends Phoenix a deletion as if it came from Discord, for edits too: delete_hook applies both. Without
// the notification, the result would only show at the next event.
static void send_event(int action, uint64_t channel, const char *json, size_t len) {
    static const char name[] = "MESSAGE_DELETE";
    static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1};
    struct { const char *name; size_t len; void *handler; uint64_t kind; } event;
    _Alignas(16) char guard[64], result[4096], effects[64];
    uint64_t notify_changes[3] = {0x8000000000000000};
    Vec none = {0, (char *)8, 0}, *done = &none;
    ((void (*)(void *, void *, const void *))ORIGINAL(LOCK))(guard, &app, &location);
    ((void (*)(void *, const char *, size_t))ORIGINAL(LOOKUP))(&event, name, sizeof name - 1);
    sending = action;
    ((void (*)(void *, void *, void *, const char *, size_t))ORIGINAL(DISPATCH))(result, *(char **)(guard + 0x18) + 0x10, &event, json, len);
    sending = RECEIVED;
    if (*(int64_t *)result == -2) done = (Vec *)(result + 8);
    ((void (*)(void *, void *, void *, void *, Vec *, int, size_t, size_t))ORIGINAL(COMMIT))(effects, &app, guard, notify_changes, done, 0, 1, 0);
    uint64_t changed[22] = {9, channel}; // "The messages of this channel changed."
    ((void (*)(void *, void *))ORIGINAL(NOTIFY))(&app, changed);
}

static int is_logged(const struct Message *message) { return message->deleted || message->history; }

static void toggle(struct Message *message) {
    size_t len;
    pthread_mutex_lock(&lock);
    message->plain = !message->plain;
    char *json = build_update(message, &len); // Leaked, like every edit.
    pthread_mutex_unlock(&lock);
    if (json) send_event(EDIT, message->channel, json, len);
}

static void clear(struct Message *message) {
    char *json = NULL;
    size_t len;
    pthread_mutex_lock(&lock);
    int deleted = message->deleted;
    free(message->history);
    message->history = NULL;
    if (deleted) {
        FILE *out = open_memstream(&json, &len);
        if (out) {
            write_ids(out, message);
            fputc('}', out);
            if (fclose(out)) json = NULL;
        }
        message->deleted = 0;
    } else {
        json = build_update(message, &len);
    }
    pthread_mutex_unlock(&lock);
    if (json) send_event(deleted ? DELETE : EDIT, message->channel, json, len);
}

static int on_click(const size_t *click) {
    uint64_t id = click[1];
    struct Message *message = &cache[slot(id)];
    for (size_t i = 0; click[0] == CLEAR_CHANNEL && i < sizeof cache / sizeof *cache; i++)
        if (cache[i].channel == id && is_logged(&cache[i])) clear(&cache[i]);
    if (click[0] != CLEAR_CHANNEL && message->id == id && is_logged(message)) (click[0] == TOGGLE ? toggle : clear)(message);
    return 1;
}

// Discord's numbers for its icons.
enum { EYE = 0x11f, CLOCK = 0x88, NO_ICON = 0xffff };

static void add_item(Vec *menu, size_t position, const char *label, int icon, int red, size_t action, uint64_t id) {
    static const struct { void *drop; size_t size, align; int (*call[3])(const size_t *); } functions = {NULL, 16, 8, {on_click, on_click, on_click}};
    // Reused after 256 items, more than open menus can hold.
    static Click clicks[256];
    static size_t next;
    Click *click = &clicks[next++ % 256];
    Text text = {0x18, label, strlen(label)};
    *click = (Click){1 << 30, 1 << 30, action, id}; // Never freed by Phoenix.
    if (menu->len == menu->capacity) ((void (*)(Vec *))ORIGINAL(GROW))(menu);
    char *item = menu->items + position * ITEM_SIZE;
    memmove(item + ITEM_SIZE, item, (menu->len++ - position) * ITEM_SIZE);
    memset(item, 0, ITEM_SIZE);
    *(uint64_t *)item = 2; // A simple item.
    *(const void **)(item + 0x10) = click;
    *(const void **)(item + 0x18) = &functions;
    ((void (*)(void *, Text *, int, int))ORIGINAL(NEW_ITEM))(item + 0x20, &text, 0, 0);
    memcpy(item + 0x20 + 0x1d8, &(uint16_t){icon}, sizeof(uint16_t));
    if (red) item[0x20 + 0x1ee] = 2;
}

static int can_add_items(void) {
    for (int n = 0; n < FUNCTIONS; n++) if (!ORIGINAL(n)) return 0;
    return 1;
}

static Vec *message_menu(Vec *out, const uint64_t *view, void *target, char *global, void *a, void *b, float width) {
    uint64_t id = view[19];
    ((void (*)(Vec *, const uint64_t *, void *, char *, void *, void *, float))ORIGINAL(MESSAGE_MENU))(out, view, target, global, a, b, width);
    struct Message *message = &cache[slot(id)];
    if (!id || message->id != id || !is_logged(message) || !can_add_items()) return out;
    app = *(void **)(global + 0x20);
    if (message->deleted && message->content) add_item(out, out->len, "Toggle Deleted Highlight", EYE, 0, TOGGLE, id);
    add_item(out, out->len, "Clear Message History", CLOCK, 1, CLEAR, id);
    return out;
}

// Runs on every frame while a menu is open, so it goes over the cache only once.
static uint64_t find_logs(const uint64_t *channels, int count) {
    for (size_t i = 0; i < sizeof cache / sizeof *cache; i++) {
        if (!is_logged(&cache[i]) || !cache[i].channel) continue;
        for (int j = 0; j < count; j++) if (cache[i].channel == channels[j]) return channels[j];
    }
    return 0;
}

static void add_channel_item(Vec *menu, uint64_t channel, char *global) {
    if (!menu->len || menu->len > menu->capacity || !can_add_items()) return;
    app = *(void **)(global + 0x20);
    add_item(menu, 1, "Clear Message Log", NO_ICON, 1, CLEAR_CHANNEL, channel); // After "Mark As Read".
}

static Vec *channel_menu(Vec *out, uint64_t channel, const char *a, size_t b, void *window, void *context) {
    ((void (*)(Vec *, uint64_t, const char *, size_t, void *, void *))ORIGINAL(CHANNEL_MENU))(out, channel, a, b, window, context);
    if (find_logs(&channel, 1)) add_channel_item(out, channel, ((char *(*)(void *))ORIGINAL(GLOBAL))(context));
    return out;
}

static Vec *dm_menu(Vec *out, uint64_t channel, size_t flag, void *context) {
    ((void (*)(Vec *, uint64_t, size_t, void *))ORIGINAL(DM_MENU))(out, channel, flag, context);
    if (find_logs(&channel, 1)) add_channel_item(out, channel, ((char *(*)(void *))ORIGINAL(GLOBAL))(context));
    return out;
}

// One of the 57 words of the view is the channel id. Submenus come from the same function.
static Vec *conversation_menu(Vec *out, void *items, size_t count, const uint64_t *view, void *context, void *(**functions)(void *)) {
    static _Thread_local int depth;
    uint64_t channel = depth ? 0 : find_logs(view, 57);
    depth++;
    ((void (*)(Vec *, void *, size_t, const uint64_t *, void *, void *))ORIGINAL(CONVERSATION_MENU))(out, items, count, view, context, functions);
    depth--;
    if (channel) add_channel_item(out, channel, functions[4](context));
    return out;
}

// Phoenix removes your own messages here, but the deletion event already handles them.
static void remove_hook(size_t a, size_t b, size_t c, size_t d, size_t e, size_t f) {
    if (!rustcord_enabled[MESSAGE_LOGGER]) ((void (*)(size_t, size_t, size_t, size_t, size_t, size_t))ORIGINAL(REMOVE))(a, b, c, d, e, f);
}

// The window keeps the ids of the elements being drawn, 40 bytes each: up to 32 in place, or else
// elsewhere. Small images stay colored, since they can be avatars or emojis.
static void *paint_image(char *window, const float *bounds, void *a, void *b, void *image, size_t frame, int grayscale) {
    const char *ids = window + 0x3c80;
    size_t count = *(const size_t *)(ids + 0x500);
    if (count > 32) count = *(const size_t *)(ids + 8), ids = *(char *const *)ids;
    pthread_mutex_lock(&lock);
    for (size_t i = 0; bounds[2] > 48 && !grayscale && i < count; i++) {
        uint64_t id;
        memcpy(&id, ids + i * 40 + 8, sizeof id);
        const struct Message *message = &cache[slot(id)];
        grayscale = id && message->id == id && message->deleted && !message->plain;
    }
    pthread_mutex_unlock(&lock);
    return ((void *(*)(char *, const float *, void *, void *, void *, size_t, int))ORIGINAL(PAINT_IMAGE))(window, bounds, a, b, image, frame, grayscale);
}

// Keeps every argument and only replaces the runs (rcx and r8). The original is 32 bytes into a Function.
_Static_assert(sizeof(Function) == 40 && offsetof(Function, original) == 32, "used below");
#define HOOK(name, n) \
    ".globl " name "\n.hidden " name "\n" name ":\n" \
    "push %rdi\npush %rsi\npush %rdx\npush %rcx\npush %r8\npush %r9\nsub $72, %rsp\n" \
    "movups %xmm0, (%rsp)\nmovups %xmm1, 16(%rsp)\nmovups %xmm2, 32(%rsp)\nmovups %xmm3, 48(%rsp)\n" \
    "mov %rdx, %rdi\nmov %rcx, %rsi\nmov %r8, %rdx\ncall rustcord_runs\n" \
    "movups (%rsp), %xmm0\nmovups 16(%rsp), %xmm1\nmovups 32(%rsp), %xmm2\nmovups 48(%rsp), %xmm3\nadd $72, %rsp\n" \
    "mov %rdx, %r10\npop %r9\npop %r8\npop %rcx\npop %rdx\npop %rsi\npop %rdi\n" \
    "mov %rax, %rcx\nmov %r10, %r8\njmp *rustcord_functions+32+40*" #n "(%rip)\n"
__asm__(".text\n" HOOK("rustcord_shape_text", 0) HOOK("rustcord_shape_line", 1));

static int is_name(struct dl_phdr_info *info, const char *p, const char *name) {
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t start = info->dlpi_addr + ph->p_vaddr;
        if (ph->p_type == PT_LOAD && (uintptr_t)p >= start && (uintptr_t)p + strlen(name) <= start + ph->p_memsz)
            return !memcmp(p, name, strlen(name));
    }
    return 0;
}

typedef struct { const char *name; size_t len; Handler handler; } Entry;

__attribute__((no_sanitize("address"))) // Scanning memory is the point.
static int hook(struct dl_phdr_info *info, size_t size, void *done) {
    (void)size;
    for (int i = 0; i < info->dlpi_phnum && !*(int *)done; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        uintptr_t *p = (uintptr_t *)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        uintptr_t *end = (uintptr_t *)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 12 <= end; p++) {
            Entry *entry = (Entry *)p; // CREATE, DELETE, DELETE_BULK, UPDATE
            if (entry[0].len != 14 || entry[1].len != 14 || entry[2].len != 19 || entry[3].len != 14) continue;
            if (!is_name(info, entry[0].name, "MESSAGE_CREATE") || !is_name(info, entry[1].name, "MESSAGE_DELETE") ||
                !is_name(info, entry[3].name, "MESSAGE_UPDATE")) continue;
            uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)p & -page;
            if (mprotect((void *)first, (uintptr_t)(entry + 4) - first, PROT_READ | PROT_WRITE)) return 1;
            on_update = entry[3].handler;
            on_delete = entry[1].handler;
            on_delete_bulk = entry[2].handler;
            entry[1].handler = delete_hook;
            entry[2].handler = bulk_hook;
            entry[3].handler = update_hook;
            *(int *)done = 1;
            break;
        }
    }
    return 1; // The first object is the main program.
}

void rustcord_start_message_logger(void) {
    int done = 0;
    dl_iterate_phdr(hook, &done);
    if (!done) { rustcord_missing("MessageLogger", "table of events"); return; }
    // Works without the menus or the colors too.
    rustcord_find("MessageLogger", rustcord_functions, FUNCTIONS);
    rustcord_replace(rustcord_functions, FUNCTIONS);
}
