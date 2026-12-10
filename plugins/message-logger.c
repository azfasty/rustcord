// Keeps deleted messages, in red, and the old versions of edited ones, in gray. Preloaded into
// Phoenix, it swaps the MESSAGE_* handlers in the event table (see message-logger.mjs) and turns
// deletions into edits. The new text holds marks, and lines drawn with a mark change color.
// Right-click menus get buttons that send Phoenix more of these events.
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
#include <sys/uio.h>
#include <unistd.h>

// Pairs of unusual spaces, because Phoenix removes invisible characters from messages.
#ifndef RED_MARK
#define RED_MARK "\xe2\x80\x86\xe2\x80\x86" // U+2006, U+2006
#endif
#define GRAY_MARK "\xe2\x80\x86\xe2\x80\x85" // U+2006, U+2005
#define MAX_HISTORY 4000

typedef struct { const char *name; size_t name_len; const char *json; size_t json_len; } Event;
typedef void *(*Handler)(void *out, void *state, Event *event, void *extra);
typedef struct { const char *at; size_t len; } Span;

static Handler on_update, on_delete;
static _Thread_local int rewriting; // Phoenix parses our own edits too: they must not be remembered.
static _Thread_local enum { RECEIVED, EDIT, DELETE } sending; // What an event from our buttons does.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// Contents are raw JSON strings, without quotes.
// shortcut: a message may evict another one, raise the size if deleted messages miss their text.
static struct Message {
    uint64_t id, channel, guild;
    char *content, *history; // The content is NULL if unknown.
    int deleted, hidden;
} cache[65536];
static struct { uint64_t id, message; } attachments[65536]; // Same limit.
static int gray_images; // Whether a message with files was deleted: without any, images are not searched.

static const char *skip_string(const char *p, const char *end) {
    for (p++; p < end && *p != '"'; p++) if (*p == '\\') p++;
    return p + 1;
}

// The end of a JSON value, which may be past the end if it is cut short.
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

// Raw value of a top-level key in a JSON object, or an empty span.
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
    Span files = get(json, "attachments");
    for (const char *p = files.at, *end = p + files.len; files.len && p < end;) {
        if (*p != '{') { p++; continue; }
        const char *next = skip_value(p, end);
        if (next > end) break;
        uint64_t file = number(get((Span){p, next - p}, "id"));
        if (file) attachments[slot(file)].id = file, attachments[slot(file)].message = id;
        p = next;
    }
    pthread_mutex_unlock(&lock);
}

// Writes a text with marks at every line end, and instead of the spaces after plain words, since
// emojis and mentions can split a line into several texts. Spaces after words with special
// characters stay, so that links and markdown keep working.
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

// The edit that shows a logged message. NULL if out of memory.
static char *build_update(const struct Message *message, size_t *len) {
    char *json = NULL;
    FILE *out = open_memstream(&json, len);
    if (!out) return NULL;
    write_ids(out, message);
    if (message->content) {
        fputs(",\"content\":\"", out);
        if (message->history && !message->hidden) fputs(message->history, out);
        if (!message->deleted || message->hidden) fputs(message->content, out);
        else write_marked(out, *message->content ? message->content : "Message deleted", RED_MARK);
        fputc('"', out);
    } else {
        // The text is unknown, and setting one would erase it: mark the message with an embed.
        fputs(",\"embeds\":[{\"type\":\"rich\",\"color\":15548997,\"description\":\"Message deleted\"}]", out);
    }
    fputc('}', out);
    return fclose(out) ? NULL : json;
}

// The edit that replaces a deletion. NULL if the event is not understood.
static char *build_deletion(Span id, Span channel, Span guild, size_t *len) {
    if (!number(id) || !number(channel)) return NULL;
    pthread_mutex_lock(&lock);
    struct Message *message = claim(number(id));
    message->channel = number(channel);
    message->guild = number(guild);
    message->deleted = 1;
    for (size_t i = 0; i < sizeof attachments / sizeof *attachments && !gray_images; i++) gray_images = attachments[i].message == message->id;
    message->hidden = 0;
    char *json = build_update(message, len);
    pthread_mutex_unlock(&lock);
    return json;
}

// Own messages must not be changed: editing one would send its history to everyone.
static int is_own(Span author) {
    Span id = get(author, "id");
    const char *data = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    char path[4096], accounts[65536];
    if (!is_string(id)) return 1;
    if (data && *data) snprintf(path, sizeof path, "%s/discord-phoenix/accounts.json", data);
    else snprintf(path, sizeof path, "%s/.local/share/discord-phoenix/accounts.json", home ? home : "");
    FILE *file = fopen(path, "r");
    if (!file) return 1;
    size_t len = fread(accounts, 1, sizeof accounts, file);
    fclose(file);
    return len < 3 || len == sizeof accounts || memmem(accounts, len, id.at, id.len);
}

// The same update with the old versions above the new text, or NULL if there are none.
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
    cache[i].hidden = 0;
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

// Runs Phoenix's update handler on our JSON, which is leaked: Phoenix may still point into it.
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
    size_t len;
    char *json = build_edit((Span){event->json, event->json_len}, &len);
    return update_with(out, state, event, extra, json ? json : event->json, json ? len : event->json_len);
}

static void *delete_hook(void *out, void *state, Event *event, void *extra) {
    if (sending == DELETE) return on_delete(out, state, event, extra);
    if (sending == EDIT) return update_with(out, state, event, extra, event->json, event->json_len);
    Span json = {event->json, event->json_len};
    size_t len;
    char *edit = build_deletion(get(json, "id"), get(json, "channel_id"), get(json, "guild_id"), &len);
    return update_with(out, state, event, extra, edit ? edit : json.at, edit ? len : json.len);
}

static void *bulk_hook(void *out, void *state, Event *event, void *extra) {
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
        // Only the last result is returned. Phoenix applies edits directly and a result is at most 96 bytes.
        void *unused = previous ? calloc(1, 512) : NULL;
        if (unused) update_with(unused, state, event, extra, previous, previous_len);
        previous = edit;
        previous_len = len;
    }
    return update_with(out, state, event, extra, previous ? previous : json.at, previous ? previous_len : json.len);
}

// gpui's TextRun. The color is hue, saturation, lightness, alpha.
typedef struct { float color[4]; char font[48]; size_t len; char rest[72]; } Run;
_Static_assert(sizeof(Run) == 144, "gpui's TextRun is 144 bytes");

// Phoenix functions: the first ones are called through pointers, which are replaced. The menus are
// also called directly, so their code is changed. The others are only called.
enum { PARSE = 4, IMAGE, PAINT_IMAGE, REMOVE, HOOKS, MESSAGE_MENU = HOOKS, CHANNEL_MENU, DM_MENU, CONVERSATION_MENU, NEW_ITEM, GROW, GLOBAL, LOOKUP, DISPATCH, LOCK, COMMIT, NOTIFY, FUNCTIONS };
__attribute__((visibility("hidden"))) void *rustcord_originals[FUNCTIONS];

// Phoenix parses every message here, including the ones loaded when a channel opens.
__attribute__((visibility("hidden"))) void *rustcord_parse(void *out, const char *json, size_t len, void *a, void *b, void *c) {
    if (!rewriting) remember((Span){json, len});
    return ((void *(*)(void *, const char *, size_t, void *, void *, void *))rustcord_originals[PARSE])(out, json, len, a, b, c);
}

// Splits runs into lines and colors the marked ones. Returns whether something changes; only writes if out is set.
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

// Called before gpui lays out a text. Returns the runs to use, and their number in rdx.
typedef struct { const Run *runs; size_t count; } Runs;
__attribute__((visibility("hidden"))) Runs rustcord_runs(const unsigned char *text, const Run *runs, size_t count) {
    static _Thread_local Run *copy;
    static _Thread_local size_t capacity;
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

// Rust values, as Phoenix lays them out. Locks and results only need enough room.
typedef struct { size_t capacity; char *items; size_t len; } Vec;
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
#define ITEM_SIZE 0x210

enum { TOGGLE, CLEAR, CLEAR_CHANNEL };
typedef struct { size_t strong, weak, action; uint64_t id; } Click; // An Rc<dyn Fn>.
static void *app; // Phoenix's shared state.

// Sends Phoenix a deletion as if it came from Discord's servers, then says that the channel changed, or the
// result would only show at the next event. Edits are sent as deletions too: delete_hook applies both.
static void send_event(int action, uint64_t channel, const char *json, size_t len) {
    static const char name[] = "MESSAGE_DELETE";
    static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1};
    struct { const char *name; size_t len; void *handler; uint64_t kind; } event;
    _Alignas(16) char guard[64], result[4096], effects[64];
    uint64_t notify_changes[3] = {0x8000000000000000};
    Vec none = {0, (char *)8, 0}, *done = &none;
    ((void (*)(void *, void *, const void *))rustcord_originals[LOCK])(guard, &app, &location);
    ((void (*)(void *, const char *, size_t))rustcord_originals[LOOKUP])(&event, name, sizeof name - 1);
    sending = action;
    ((void (*)(void *, void *, void *, const char *, size_t))rustcord_originals[DISPATCH])(result, *(char **)(guard + 0x18) + 0x10, &event, json, len);
    sending = RECEIVED;
    if (*(int64_t *)result == -2) done = (Vec *)(result + 8);
    ((void (*)(void *, void *, void *, void *, Vec *, int, size_t, size_t))rustcord_originals[COMMIT])(effects, &app, guard, notify_changes, done, 0, 1, 0);
    uint64_t changed[22] = {9, channel}; // "The messages of this channel changed."
    ((void (*)(void *, void *))rustcord_originals[NOTIFY])(&app, changed);
}

static int is_logged(const struct Message *message) { return message->deleted || message->history; }

static void toggle(struct Message *message) {
    size_t len;
    pthread_mutex_lock(&lock);
    message->hidden = !message->hidden;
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

static void add_item(Vec *menu, const char *label, size_t action, uint64_t id) {
    static const struct { void *drop; size_t size, align; int (*call[3])(const size_t *); } functions = {NULL, 16, 8, {on_click, on_click, on_click}};
    // shortcut: reused after 256 items, more than the menus on screen can hold.
    static Click clicks[256];
    static size_t next;
    Click *click = &clicks[next++ % 256];
    Text text = {0x18, label, strlen(label)};
    *click = (Click){1 << 30, 1 << 30, action, id}; // Never freed by Phoenix.
    if (menu->len == menu->capacity) ((void (*)(Vec *))rustcord_originals[GROW])(menu);
    char *item = menu->items + menu->len++ * ITEM_SIZE;
    memset(item, 0, ITEM_SIZE);
    *(uint64_t *)item = 2; // A simple item.
    *(const void **)(item + 0x10) = click;
    *(const void **)(item + 0x18) = &functions;
    ((void (*)(void *, Text *, int, int))rustcord_originals[NEW_ITEM])(item + 0x20, &text, 0, 0);
}

static int can_add_items(void) {
    for (int n = 0; n < FUNCTIONS; n++) if (!rustcord_originals[n]) return 0;
    return 1;
}

// Builds the items of a message's menu.
static Vec *message_menu(Vec *out, const uint64_t *view, void *target, char *global, size_t a, size_t b, void *context, float width) {
    uint64_t id = view[17];
    ((void (*)(Vec *, const uint64_t *, void *, char *, size_t, size_t, void *, float))rustcord_originals[MESSAGE_MENU])(out, view, target, global, a, b, context, width);
    struct Message *message = &cache[slot(id)];
    if (!id || message->id != id || !is_logged(message) || !can_add_items()) return out;
    app = *(void **)(global + 0x20);
    if (message->content) add_item(out, message->hidden ? "Show log" : "Hide log", TOGGLE, id);
    add_item(out, "Clear log", CLEAR, id);
    return out;
}

// The first of these channels that has logs, or 0. Menus ask for this on every frame: one pass over the cache.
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
    add_item(menu, "Clear all logs in this channel", CLEAR_CHANNEL, channel);
}

static Vec *channel_menu(Vec *out, uint64_t channel, void *window, void *context) {
    ((void (*)(Vec *, uint64_t, void *, void *))rustcord_originals[CHANNEL_MENU])(out, channel, window, context);
    if (find_logs(&channel, 1)) add_channel_item(out, channel, ((char *(*)(void *))rustcord_originals[GLOBAL])(context));
    return out;
}

static Vec *dm_menu(Vec *out, uint64_t channel, size_t flag, void *context) {
    ((void (*)(Vec *, uint64_t, size_t, void *))rustcord_originals[DM_MENU])(out, channel, flag, context);
    if (find_logs(&channel, 1)) add_channel_item(out, channel, ((char *(*)(void *))rustcord_originals[GLOBAL])(context));
    return out;
}

// The menu of a conversation, described by 22 words. One is its id. The last two arguments are a
// trait object that gives the shared state.
static Vec *conversation_menu(Vec *out, size_t a, size_t b, size_t c, const uint64_t *view, void *context, void *(**functions)(void *)) {
    uint64_t channel = find_logs(view, 22);
    ((void (*)(Vec *, size_t, size_t, size_t, const uint64_t *, void *, void *))rustcord_originals[CONVERSATION_MENU])(out, a, b, c, view, context, functions);
    if (channel) add_channel_item(out, channel, functions[4](context));
    return out;
}

// Phoenix removes your own message here once Discord has deleted it. The deletion event does the rest.
__attribute__((visibility("hidden"))) void rustcord_remove(void) {}

static _Thread_local int gray;

// Whether an image belongs to a deleted message.
// shortcut: only files sent with a message, previews of links stay colored.
static int is_gray(const char *url, size_t len) {
    static const char part[] = "/attachments/";
    const char *end = url + len, *p = memmem(url, len, part, sizeof part - 1);
    uint64_t id = 0;
    if (p) p = memchr(p + sizeof part - 1, '/', end - p - (sizeof part - 1)); // Skips the channel.
    while (p && ++p < end && isdigit((unsigned char)*p)) id = id * 10 + (*p - '0');
    if (!id) return 0;
    pthread_mutex_lock(&lock);
    uint64_t owner = attachments[slot(id)].id == id ? attachments[slot(id)].message : 0;
    const struct Message *message = &cache[slot(owner)];
    int result = owner && message->id == owner && message->deleted && !message->hidden;
    pthread_mutex_unlock(&lock);
    return result;
}

static int copy_memory(const void *from, void *to, size_t len) {
    struct iovec local = {to, len}, remote = {(void *)from, len};
    return from && process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == (ssize_t)len;
}

// Whether the words, or what they point to, hold the address of a deleted image: a pointer and a length.
// The pointers are guesses, so they are read by the kernel, which fails instead of crashing.
static int has_gray_url(const uint64_t *words, int count, int depth) {
    char url[512];
    for (int i = 0; i + 1 < count; i++) {
        if (words[i + 1] < 40 || words[i + 1] >= 4096 || words[i] < 4096 || words[i] >> 47) continue;
        size_t len = words[i + 1] < sizeof url ? words[i + 1] : sizeof url;
        for (int skip = 0; skip <= 16; skip += 16) // Shared strings start with two counts.
            if (copy_memory((char *)words[i] + skip, url, len) && is_gray(url, len)) return 1;
    }
    for (int i = 0; depth && i < count; i++) {
        uint64_t pointed[16];
        if (words[i] < 4096 || words[i] >> 47 || words[i] % 8) continue;
        if (copy_memory((void *)words[i], pointed, sizeof pointed) && has_gray_url(pointed, 16, depth - 1)) return 1;
    }
    return 0;
}

// Draws an image element, which calls rustcord_paint_image. Its source, at 0x308, may be a Rust closure:
// 4, an Arc (two counts then the values), and a table with the size of the values.
__attribute__((visibility("hidden"))) void *rustcord_image(const char *element, void *a, void *b, void *c, void *d, void *e, void *f, void *g) {
    const uint64_t *source = (const uint64_t *)(element + 0x308);
    if (gray_images && element[0x300] == 0x1a && source[0] == 4) {
        size_t size = ((const size_t *)source[2])[1] / 8;
        gray = has_gray_url((const uint64_t *)source[1] + 2, size < 64 ? size : 64, 1);
    }
    void *result = ((void *(*)(const char *, void *, void *, void *, void *, void *, void *, void *))rustcord_originals[IMAGE])(element, a, b, c, d, e, f, g);
    gray = 0;
    return result;
}

__attribute__((visibility("hidden"))) void *rustcord_paint_image(void *window, void *bounds, void *a, void *b, void *image, size_t frame, int grayscale) {
    return ((void *(*)(void *, void *, void *, void *, void *, size_t, int))rustcord_originals[PAINT_IMAGE])(window, bounds, a, b, image, frame, grayscale || gray);
}

// Keeps every argument, including those on the stack, and only replaces the runs (rcx and r8).
#define HOOK(n) \
    "rustcord_hook" #n ":\n" \
    "push %rdi\npush %rsi\npush %rdx\npush %rcx\npush %r8\npush %r9\nsub $72, %rsp\n" \
    "movups %xmm0, (%rsp)\nmovups %xmm1, 16(%rsp)\nmovups %xmm2, 32(%rsp)\nmovups %xmm3, 48(%rsp)\n" \
    "mov %rdx, %rdi\nmov %rcx, %rsi\nmov %r8, %rdx\ncall rustcord_runs\n" \
    "movups (%rsp), %xmm0\nmovups 16(%rsp), %xmm1\nmovups 32(%rsp), %xmm2\nmovups 48(%rsp), %xmm3\nadd $72, %rsp\n" \
    "mov %rdx, %r10\npop %r9\npop %r8\npop %rcx\npop %rdx\npop %rsi\npop %rdi\n" \
    "mov %rax, %rcx\nmov %r10, %r8\njmp *rustcord_originals+8*" #n "(%rip)\n"
__asm__(".text\n" HOOK(0) HOOK(1) HOOK(2) HOOK(3));
__asm__(".section .data.rel.ro,\"aw\"\n.balign 8\n.globl rustcord_hooks\n.hidden rustcord_hooks\nrustcord_hooks:\n"
        ".quad rustcord_hook0, rustcord_hook1, rustcord_hook2, rustcord_hook3, rustcord_parse, rustcord_image, rustcord_paint_image, rustcord_remove\n.text\n");
__attribute__((visibility("hidden"))) extern void *const rustcord_hooks[HOOKS];

// The start of each function. The first four receive a text in rdx and its runs in rcx and r8.
#define SIGNATURE(bytes) {bytes, sizeof bytes - 1}
static const struct { const char *bytes; size_t len; } signatures[FUNCTIONS] = {
    SIGNATURE( // shape_text
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x02\x00\x00\x49\x89\xf7\x48\x89\xbc\x24"
        "\xf0\x00\x00\x00\x0f\x28\x94\x24\xc0\x02\x00\x00\xf3\x0f\x11\x84\x24\x8c\x00\x00\x00\x44\x89\x8c"
        "\x24\xc8\x00\x00\x00\xf3\x0f\x11\x8c\x24\xcc\x00\x00\x00\x4b\x8d\x04\xc0\x48\xc1\xe0\x04\x48\x01"
        "\xc8"),
    SIGNATURE( // shape_line
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x28\x0c\x00\x00\xf3\x0f\x11\x4c\x24\x1c\x44"
        "\x89\x4c\x24\x18\x48\x89\x4c\x24\x20\xf3\x0f\x11\x44\x24\x14\x48\x89\x54\x24\x08\x48\x89\x74\x24"
        "\x38\x48\x89\x7c\x24\x30\x48\xc7\x84\x24\x20\x0c\x00\x00\x00\x00\x00\x00\x4c\x89\x44\x24\x28\x4d"
        "\x85\xc0\x0f\x84\xae\x05\x00\x00"),
    SIGNATURE( // discord_text_model, first call
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x98\x0d\x00\x00\xf3\x0f\x11\x54\x24\x24\xf3"
        "\x0f\x11\x44\x24\x1c\x48\x89\xfb\x83\xbc\x24\xd0\x0d\x00\x00\x00\x0f\x85\x5a\x01\x00\x00\x80\xbc"
        "\x24\xe0\x0d\x00\x00\x01\x0f\x85\x4c\x01\x00\x00\x49\x83\x39\x00\x0f\x85\x42\x01\x00\x00\x4d\x89"
        "\xc7\x49\x89\xcd\x49\x89\xd4\x48"),
    SIGNATURE( // discord_text_model
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x48\x03\x00\x00\x66\x0f\x7e\x4c\x24\x68\xf3"
        "\x0f\x11\x44\x24\x5c\x49\x89\xcc\x49\x89\xff\x80\xbc\x24\x90\x03\x00\x00\x01\x0f\x94\xc0\x48\x83"
        "\xbc\x24\x80\x03\x00\x00\x00\x0f\x95\xc1\x84\xc1\x0f\x84\xae\x00\x00\x00\x44\x89\xcd\x4d\x89\xc6"
        "\x40\x80\xfd\x02\x0f\x94\x44\x24"),
    SIGNATURE( // Message, from JSON
        "\x41\x57\x41\x56\x53\x48\x81\xec\xd0\x05\x00\x00\x48\x89\xfb\x48\x89\x74\x24\x20\x48\x89\x54\x24"
        "\x28\x0f\x57\xc0\x0f\x11\x44\x24\x30\x48\x89\x74\x24\x40\x48\x89\x54\x24\x48\x48\xc7\x44\x24\x08"
        "\x00\x00\x00\x00\x48\xc7\x44\x24\x10\x01\x00\x00\x00\x48\xc7\x44\x24\x18\x00\x00\x00\x00\xc6\x44"
        "\x24\x50\x80\x48\x89\x4c\x24\x60\x4c\x89\x44\x24\x68\x4c\x89\x4c\x24\x58\x48\x8d\x44\x24\x58\x48"
        "\x89\x04\x24\x48\x8d\xbc\x24\x20\x03\x00"),
    SIGNATURE( // image element
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xb8\x05\x00\x00\x48\x89\x4c\x24\x20\x49\x89"
        "\xfd\x0f\xb6\x87\xd8\x02\x00\x00\x3d\xfe\x00\x00\x00\x74\x3b\x3d\xff\x00\x00\x00\x75\x19\x49\x8b"
        "\x85\xe0\x02\x00\x00\x48\xff\x00\x0f\x84\xcb\x24\x00\x00\x4d\x8b"),
    SIGNATURE( // paint image
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x28\x03\x00\x00\x4c\x89\xc3\x49\x89\xd4\x4c"
        "\x89\x84\x24\xc8\x01\x00\x00\xf3\x0f\x7e\x06\xf3\x0f\x7e\x1a\x66\x0f\x6f\xe0\x66\x0f\x72\xe4\x1f"
        "\x66\x0f\x72\xd4\x01\x66\x0f\xef\xe0\x66\x0f\x6f\xcb\x66\x0f\x72"),
    SIGNATURE( // remove message
        "\x53\x48\x83\xec\x20\x48\x89\xfb\xff\x15\xe2\x8c\x65\x03\x48\xb8\x0e\x00\x00\x00\x00\x00\x00\x80"),
    SIGNATURE( // message menu
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x00\x10\x00\x00\x48\xc7\x04\x24\x00\x00\x00"
        "\x00\x48\x81\xec\xc8\x00\x00\x00\x45\x89\xcf\x49\x89\xcd\x48\x89\x54\x24\x20\x48\x89\xf3\x48\x89"
        "\x7c\x24\x08\xf3\x0f\x11\x44\x24\x7c\x44\x88\x44\x24\x2f\x48\x8d"),
    SIGNATURE( // channel menu
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x00\x10\x00\x00\x48\xc7\x04\x24\x00\x00\x00"
        "\x00\x48\x81\xec\x88\x0a\x00\x00\x49\x89\xcf\x49\x89\xd4\x49\x89\xf6\x48\x89\xfb\x48\x89\xf7\x48"
        "\x89\xd6\x48\x89\xca\xe8\x65\x3c\x00\x00\x84\xc0\x0f\x84\xd8\x00"),
    SIGNATURE( // direct message menu
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xd8\x0b\x00\x00\x49\x89\xcf\x41\x89\xd5\x49"
        "\x89\xf6\x48\x89\x7c\x24\x10\x48\x89\xb4\x24\xf0\x00\x00\x00\x48\x89\xcf\xff\x15\x7a\x76\x11\x0b"
        "\x48\x89\xc7\xff\x15\x79\x74\x0f\x0b\x48\x8b\x00\xf0\x48\xff\x00"),
    SIGNATURE( // conversation menu
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x00\x10\x00\x00\x48\xc7\x04\x24\x00\x00\x00"
        "\x00\x48\x81\xec\x28\x06\x00\x00\x4c\x89\x4c\x24\x20\x4d\x89\xc5\x48\x89\xd3\x48\x89\xbc\x24\xe8"
        "\x01\x00\x00\x48\x89\x74\x24\x10\x48\x89\x54\x24\x58\x48\x89\x4c"),
    SIGNATURE( // new menu item
        "\x48\x89\xf8\x40\xb7\xff\x40\x88\xb8\xa8\x00\x00\x00\x0f\x10\x06\x0f\x11\x80\x90\x00\x00\x00\x48"
        "\x8b\x76\x10\x48\x89\xb0\xa0\x00\x00\x00\x40\x88\xb8\xc0\x00\x00\x00\x48\x83\x60\x38\x00\x48\xc7"
        "\x40\x40\x08\x00\x00\x00\x48\x83\x60\x48\x00\x88\x90\xd0\x01\x00"),
    SIGNATURE( // grow menu
        "\x50\x48\x8b\x37\x6a\x01\x5a\x6a\x08\x59\x41\xb8\x10\x02\x00\x00"),
    SIGNATURE( // global
        "\x53\x48\x83\xec\x40\x48\x89\xfb\xff\x15\xf4\xa5\xa0\x08\x48\x85\xc0\x75\x55\x48\x8d\x05\x25\x8a"),
    SIGNATURE( // event lookup
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x83\xec\x48\x49\x89\xd6\x49\x89\xf7\x48\x89\xfb\x8b"),
    SIGNATURE( // event dispatch
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x18\x01\x00\x00\x4d\x89\xc7\x49\x89\xcd\x48"
        "\x89\xd5\x49\x89\xf4\x48\x89\xfb\x48\x8b\x42\x10\x48\x89\x44\x24\x10\x44\x0f\xb6\x72\x18\x44\x89"
        "\xf7\xff\x15\x09\xa0\x34\x01\x88\x44\x24\x0e\x88\x54\x24\x0f\x48"),
    SIGNATURE( // lock state
        "\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x18\x49\x89\xd7\x48\x89\xfb\x4c\x8b\x26\x49\x8d\x7c\x24"),
    SIGNATURE( // commit state
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xc8\x00\x00\x00\x44\x89\x4c\x24\x74\x4c\x89"
        "\x44\x24\x60\x49\x89\xd6\x48\x89\x74\x24\x68\x48\x89\xbc\x24\xa8\x00\x00\x00\x48\x8b\x01\x48\xbe"
        "\x00\x00\x00\x00\x00\x00\x00\x80\x48\x31\xc6\x48\x85\xc0\xba\x02"),
    SIGNATURE( // notify
        "\x41\x56\x53\x48\x81\xec\xb8\x00\x00\x00\x48\x89\xfb\x4c\x8d\x74\x24\x08\xba\xb0\x00\x00\x00\x4c"
        "\x89\xf7\xff\x15\x18\xe9\x57\x03"),
};

// Makes a function jump to another one. All the menus start with 17 bytes that work anywhere:
// six registers saved, then the stack pointer moved.
static void redirect(int n, void *hook) {
    unsigned char *code = rustcord_originals[n];
    uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)code & -page;
    size_t len = (uintptr_t)code + 17 - first;
    unsigned char *copy = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    unsigned char jump[14] = {0xff, 0x25}; // To the address that follows.
    if (copy == MAP_FAILED) { rustcord_originals[n] = NULL; return; }
    memcpy(copy, code, 17);
    memcpy(jump + 6, &(void *){code + 17}, 8);
    memcpy(copy + 17, jump, sizeof jump);
    if (mprotect(copy, page, PROT_READ | PROT_EXEC) || mprotect((void *)first, len, PROT_READ | PROT_WRITE | PROT_EXEC)) { rustcord_originals[n] = NULL; return; }
    rustcord_originals[n] = copy;
    memcpy(jump + 6, &hook, 8);
    memcpy(code, jump, sizeof jump);
    mprotect((void *)first, len, PROT_READ | PROT_EXEC);
}

// Each function is called through one pointer, so replacing it is enough.
static int hook_text(struct dl_phdr_info *info, size_t size, void *unused) {
    (void)size, (void)unused;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X)) continue;
        for (int n = 0; n < FUNCTIONS; n++)
            rustcord_originals[n] = memmem((void *)(info->dlpi_addr + ph->p_vaddr), ph->p_filesz, signatures[n].bytes, signatures[n].len);
    }
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        void **p = (void **)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        void **end = (void **)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 1 <= end; p++) {
            for (int n = 0; n < HOOKS; n++) {
                if (!rustcord_originals[n] || *p != rustcord_originals[n]) continue;
                uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)p & -page;
                if (mprotect((void *)first, page, PROT_READ | PROT_WRITE)) return 1;
                *p = rustcord_hooks[n];
                break;
            }
        }
    }
    return 1;
}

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
            if (entry[0].len != 14 || entry[1].len != 13 || entry[2].len != 18 || entry[3].len != 14) continue;
            if (!is_name(info, entry[0].name, "MESSAGE_CREATE") || !is_name(info, entry[1].name, "MESSAGE_DELETE") ||
                !is_name(info, entry[3].name, "MESSAGE_UPDATE")) continue;
            uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)p & -page;
            if (mprotect((void *)first, (uintptr_t)(entry + 4) - first, PROT_READ | PROT_WRITE)) return 1;
            on_update = entry[3].handler;
            on_delete = entry[1].handler;
            entry[1].handler = delete_hook;
            entry[2].handler = bulk_hook;
            entry[3].handler = update_hook;
            entry[1].len = 14; // Undoes the static patch, which stays as a fallback.
            entry[2].len = 19;
            *(int *)done = 1;
            break;
        }
    }
    return 1; // The first object is the main program.
}

__attribute__((constructor)) static void start(void) {
    int done = 0, found = 0;
    unsetenv("LD_PRELOAD"); // Programs Phoenix opens must not inherit it.
    dl_iterate_phdr(hook, &done);
    if (done) dl_iterate_phdr(hook_text, NULL);
    void *menus[] = {message_menu, channel_menu, dm_menu, conversation_menu};
    for (int n = 0; n < 4; n++) if (rustcord_originals[MESSAGE_MENU + n]) redirect(MESSAGE_MENU + n, menus[n]);
    for (int n = 0; n < FUNCTIONS; n++) found += !!rustcord_originals[n];
    if (done) fprintf(stderr, "RustCord: message-logger ready, %d/%d functions\n", found, FUNCTIONS);
    else fputs("RustCord: message-logger did not find the event table\n", stderr);
}
