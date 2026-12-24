// What the plugins ask of Discord itself: the accounts that are connected, requests to its server, which
// it sends as it does with its own, and small messages at the top of its window.
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "json.h"
#include "rustcord.h"

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t capacity; const char *at; size_t len; } String;
typedef struct { uint64_t words[9]; } Value; // Of JSON. The first word is its kind, or anything else for an object.
typedef struct { String name; Value value; uint64_t hash; } Entry; // Of an object.
typedef struct { void *future; const void *functions; const char *path; size_t path_len; const Value *body; char *api; const void *options; unsigned char method, unknown[0x18]; unsigned char state; } Call;
typedef struct { int64_t result; uint64_t unknown[7]; const char *body; size_t len; uint64_t others; uint16_t status; } Accepted;
typedef struct { int64_t result; uint64_t code; String message; Value body; uint16_t status; } Refused;
typedef struct { void (*drop)(void *self); size_t size, align; void *(*poll)(void *out, void *self, void **context); } Future;
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
typedef struct { uint64_t start[15]; uint16_t icon; char unknown; unsigned char kind; uint32_t last; } Shown;
_Static_assert(offsetof(Call, state) == 0x51 && offsetof(Accepted, status) == 0x58 && offsetof(Refused, status) == 0x70 && offsetof(Shown, kind) == 0x7b && sizeof(Shown) == 0x80, "Phoenix's sizes");
#define KIND(kind) (UINT64_C(1) << 63 | (kind))
enum { NOTHING, BOOLEAN, NUMBER, STRING, ARRAY };
enum { REFUSED = 1, ACCEPTED = -1, PENDING = -2 };

static void *poll_call(void *out, Call *call, void **context);
static void finish_update(void *app);
static SYSTEM(Pair, void) receive_input(void *window, const void *input);
enum { CALL, RUN, MORE_RUN = RUN + 4, LAUNCH = MORE_RUN, FINISH_UPDATE = LAUNCH + 32, RECEIVE_INPUT, SHOW, CLIENT, READ_STATE, WINDOW_STATE, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [CALL] = {"send a request to its server",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec 00 10 00 00 48 c7 04 24 00 00 00 00 48 81 ec 00 10 00 00 48 c7 04 24 00 00 00 00 "
        "48 83 ec ?? 49 89 d7 48 89 f3 49 89 fe 0f b6 46 51 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 c6 43 50 01 4c 8b 63 "
        "28 0f b6 6b 38 83 fd 0a|"
        "55 41 57 41 56 41 55 41 54 53 48 81 ec 00 10 00 00 48 c7 04 24 00 00 00 00 48 81 ec 00 10 00 00 48 c7 04 24 00 00 00 00 "
        "48 81 ec ?? ?? 00 00 49 89 d7 48 89 f3 49 89 fe 0f b6 46 51 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 c6 43 50 01 "
        "4c 8b 63 28 0f b6 6b 38 83 fd 0a",
        "55 41 57 41 56 41 55 41 54 56 57 53 b8 ?? ?? 00 00 e8 ?? ?? ?? ?? 48 29 c4 48 8d ac 24 80 00 00 00 48 c7 85 ?? ?? ?? "
        "?? fe ff ff ff 4c 89 c7 49 89 d1 48 89 ce 0f b6 42 51 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 48 89 95 ?? ?? ?? ?? "
        "ff e0 41 c6 41 50 01 49 8b 59 28 45 0f b6 71 38 41 83 fe 0a"), poll_call, 0, NULL},
    // Several copies of the same.
    [RUN ... MORE_RUN - 1] = {NULL,
        SYSTEM("50 48 89 f7 48 8d 05 ?? ?? ?? ?? 48 89 d6 48 89 c2 ff 15 ?? ?? ?? ?? 48 89 e7 48 89 07 ff 15 ?? ?? ?? ?? 58 c3",
        "48 83 ec 28 4c 89 c0 48 89 d1 4c 8d 05 ?? ?? ?? ?? 48 89 c2 e8 ?? ?? ?? ?? 48 8d 4c 24 20 48 89 01 e8 ?? ?? ?? ?? 90 "
        "48 83 c4 28 c3"), NULL, 0, NULL},
    // Each gets one thing from the server and only needs an account.
    [LAUNCH ... FINISH_UPDATE - 1] = {NULL,
        SYSTEM("48 81 ec ?? ?? 00 00 48 8d 44 24 08 48 89 38 c6 80 ?? ?? 00 00 00 48 89 c7 ff 15 ?? ?? ?? ?? 48 81 c4 ?? ?? 00 00 c3",
        "48 81 ec ?? ?? 00 00 48 8d 44 24 28 48 89 08 c6 80 ?? ?? 00 00 00 48 89 c1 e8 ?? ?? ?? ?? 90 48 81 c4 ?? ?? 00 00 c3"), NULL, 0, NULL},
    [FINISH_UPDATE] = {"finish an update of the window",
        SYSTEM("53 48 89 fb 48 8b 87 ?? ?? 00 00 48 83 f8 01 75 ?? 48 89 df e8 ?? ?? ?? ?? 48 8b 83 ?? ?? 00 00 48 ff c8 48 89 83 ?? ?? "
        "00 00 5b c3",
        "56 48 83 ec 20 48 89 ce 48 8b 81 ?? ?? 00 00 48 83 f8 01 75 ?? 48 89 f1 e8 ?? ?? ?? ?? 48 8b 86 ?? ?? 00 00 48 ff c8 "
        "48 89 86 ?? ?? 00 00 48 83 c4 20 5e c3"), finish_update, 0, NULL},
    [RECEIVE_INPUT] = {"receive the mouse and the keyboard",
        SYSTEM("41 56 53 48 81 ec a8 00 00 00 48 89 fb 48 8d 57 28 48 8b 46 40 48 89 84 24 80 00 00 00 0f 10 06 0f 10 4e 10 0f 10 56 20 "
        "0f 10 5e 30 0f 29 5c 24 70 0f 29 54 24 60 0f 29 4c 24 50 0f 29 44 24 40",
        "55 56 57 48 81 ec e0 00 00 00 48 8d ac 24 80 00 00 00 48 c7 45 58 fe ff ff ff 48 89 ce 4c 8d 41 28 48 8b 42 50 48 89 "
        "45 10 0f 10 42 40 0f 29 45 00 0f 10 02 0f 10 4a 10 0f 10 52 20 0f 10 5a 30"), receive_input, 0, NULL},
    [SHOW] = {"show a message",
        SYSTEM("41 57 41 56 41 54 53 48 81 ec 98 00 00 00 89 cb 49 89 f6 49 89 ff 48 8b 42 10 48 89 e6 48 89 46 10 0f 10 02 0f 29 06 4c "
        "8d 64 24 18 4c 89 e7 ff 15 ?? ?? ?? ?? 41 88 5c 24 7b 4c 89 ff 4c 89 f6 4c 89 e2 ff 15 ?? ?? ?? ?? 48 81 c4 98 00 00 00",
        "41 56 56 57 53 48 81 ec b8 00 00 00 44 89 cb 48 89 d6 48 89 cf 49 8b 40 10 48 8d 54 24 20 48 89 42 10 41 0f 10 00 0f "
        "29 02 4c 8d 74 24 38 4c 89 f1 e8 ?? ?? ?? ?? 41 88 5e 7b 48 89 f9 48 89 f2 4d 89 f0 e8 ?? ?? ?? ??"),
        NULL, 0, NULL},
    [CLIENT] = {"client of an account",
        SYSTEM("41 57 41 56 53 49 89 f6 48 89 fb 48 89 d7 ff 15 ?? ?? ?? ?? 48 85 c0 74 ?? 48 89 c7 48 89 de e8 ?? ?? ?? ?? 48 85 c0 74 "
        "?? 49 89 c7 48 8d 78 20 48 33 58 30 ff 15 ?? ?? ?? ??",
        "56 57 53 48 83 ec 20 48 89 d7 48 89 ce 4c 89 c1 e8 ?? ?? ?? ?? 48 85 c0 74 ?? 48 89 c1 48 89 f2 e8 ?? ?? ?? ?? 48 85 "
        "c0 74 ?? 48 89 c3 48 8d 48 20 48 33 70 30"), NULL, 0, NULL},
    [READ_STATE] = {"read the state of a client", // Not called: it tells where a client keeps its state.
        READ_STATE_CODE, NULL, 0, NULL},
    [WINDOW_STATE] = {"state of a window", WINDOW_STATE_CODE, NULL, 0, NULL},
};
static const Future *launched;
static void *(*all_clients)(void *app);
static char *(*find_client)(void *all, uint64_t key);
static void (*new_message)(Shown *out, const Text *text), (*add_message)(const void *window, void *app, const Shown *shown);
static int state_place;

enum { PARTS = 64 };
typedef struct Request {
    struct Request *next;
    Client client;
    char *path;
    int method, is_done, part_count;
    Value body;
    void *parts[PARTS], *future;
    AnswerHandler answer;
    void *data;
} Request;
typedef struct Message { struct Message *next; int is_error, icon; char text[]; } Message;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Request *incoming; // Not started yet.
static void *const *wake; // Tells tokio to run our task again.
static void *wake_data;
static Message *messages;
static atomic_int is_waiting, is_running;
static char *_Atomic last_api;
static _Atomic time_t last_input;
static _Thread_local Request *current;

static time_t seconds(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC_COARSE, &now);
    return now.tv_sec;
}

// Memory that is freed with the request.
static void *keep(Request *request, size_t size) {
    void *part = request->part_count < PARTS ? calloc(1, size + !size) : NULL;
    if (part) request->parts[request->part_count++] = part;
    return part;
}

static void forget(Request *request) {
    while (request->part_count) free(request->parts[--request->part_count]);
    free(request->future), free(request->path), free(request);
}

// The next name of an object, if it is one, and the next value. Starts after the bracket.
static int next_value(Span *rest, int is_object, Span *name, Span *value) {
    const char *p = rest->at, *end = p + rest->len;
    while (p < end && *p && strchr(", \t\r\n", *p)) p++;
    if (is_object) {
        if (p >= end || *p != '"') return 0;
        const char *after = skip_string(p, end);
        *name = (Span){p, after - p};
        p = skip_space(after, end);
        if (p >= end || *p != ':') return 0;
        p = skip_space(p + 1, end);
    }
    const char *after = skip_value(p, end);
    if (p >= end || after > end || after == p) return 0;
    *value = (Span){p, after - p}, *rest = (Span){after, end - after};
    return 1;
}

// Makes what Discord makes of some JSON, only with whole and positive numbers.
static int read_json(Request *request, Span json, Value *out) {
    static const unsigned char empty[16] = {255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255}; // A hash table without entries.
    char kind = json.len ? *json.at : 0;
    int is_object = kind == '{';
    *out = (Value){{KIND(NOTHING)}};
    if (kind == 'n') return 1;
    if (kind == 't' || kind == 'f') { *out = (Value){{KIND(BOOLEAN), kind == 't'}}; return 1; }
    if (kind >= '0' && kind <= '9') { *out = (Value){{KIND(NUMBER), 0, strtoull(json.at, NULL, 10)}}; return 1; }
    if (is_string(json)) {
        char *text = keep(request, json.len);
        if (text) *out = (Value){{KIND(STRING), json.len, (uint64_t)text, unescape(text, json)}};
        return !!text;
    }
    if (!is_object && kind != '[') return 0;
    size_t count = 0;
    Span rest = {json.at + 1, json.len - 2}, name, value;
    while (next_value(&rest, is_object, &name, &value)) count++;
    char *items = keep(request, count * (is_object ? sizeof(Entry) : sizeof(Value)));
    if (!items) return 0;
    rest = (Span){json.at + 1, json.len - 2};
    for (size_t i = 0; i < count && next_value(&rest, is_object, &name, &value); i++) {
        Value text, *to = is_object ? &((Entry *)items)[i].value : &((Value *)items)[i];
        if (!read_json(request, value, to)) return 0;
        if (!is_object) continue;
        if (!read_json(request, name, &text)) return 0;
        ((Entry *)items)[i].name = (String){text.words[1], (const char *)text.words[2], text.words[3]};
    }
    *out = is_object ? (Value){{count, (uint64_t)items, count, (uint64_t)empty, 0, 0, count}} : (Value){{KIND(ARRAY), count, (uint64_t)items, count}};
    return 1;
}

// The most precise message of a refusal, which is the deepest: {"message": "Invalid Form Body", "errors": {"bio": {"_errors": [{"message": ...
static void read_message(const Value *value, String *message) {
    const uint64_t *words = value->words;
    if (words[0] == KIND(ARRAY)) for (size_t i = 0; i < words[3]; i++) read_message((const Value *)words[2] + i, message);
    if (words[0] >> 63) return;
    for (const Entry *entry = (const Entry *)words[1]; entry < (const Entry *)words[1] + words[2]; entry++) {
        const uint64_t *inside = entry->value.words;
        if (entry->name.len == 7 && !memcmp(entry->name.at, "message", 7) && inside[0] == KIND(STRING)) *message = (String){0, (const char *)inside[2], inside[3]};
        else read_message(&entry->value, message);
    }
}

static void finish(Request *request, const void *out) {
    const Accepted *accepted = out;
    const Refused *refused = out;
    char message[256] = "";
    Answer answer = {.message = message, .client = &request->client};
    if (accepted->result == ACCEPTED) answer.status = accepted->status, answer.json = accepted->body, answer.len = accepted->body ? accepted->len : 0;
    else if (refused->result == REFUSED && refused->status >= 400 && refused->status < 600) {
        String text = refused->message;
        read_message(&refused->body, &text);
        size_t len = text.len < sizeof message ? text.len : sizeof message - 1;
        memcpy(message, text.at, len);
        answer.status = refused->status;
    }
    request->answer(&answer, request->data);
    request->is_done = 1;
}

// Phoenix keeps a client while this count is not 0. If we were the last to use it, it stays in memory, which is rare.
static void release(char *client) {
    atomic_size_t *uses = (atomic_size_t *)client;
    for (size_t count = *uses; count > 1 && !atomic_compare_exchange_weak(uses, &count, count - 1);) {}
}

// A task that never ends, and sends the requests.
static int run(void *self, void **context) {
    static Request *started;
    static _Alignas(16) char ignored[4096];
    void *const *waker = context[0];
    (void)self;
    pthread_mutex_lock(&lock);
    if (!wake) {
        Pair copy = rustcord_pair(((void *const *)waker[0])[0], (uint64_t[6]){(uint64_t)waker[1]});
        wake = (void *const *)copy.words[0], wake_data = (void *)copy.words[1];
    }
    Request *added = incoming;
    incoming = NULL;
    pthread_mutex_unlock(&lock);
    for (Request *next; added; added = next) next = added->next, added->next = started, started = added;
    for (Request **at = &started; *at;) {
        Request *request = *at;
        current = request;
        launched->poll(ignored, request->future, context);
        if (current) current = NULL, request->answer(&(Answer){.message = "", .client = &request->client}, request->data), request->is_done = 1; // It did not send anything.
        if (!request->is_done) { at = &request->next; continue; }
        *at = request->next;
        launched->drop(request->future);
        release(request->client.at);
        forget(request);
    }
    return 1; // Not finished.
}

static void stop(void *self) { // When Discord quits.
    (void)self;
    pthread_mutex_lock(&lock);
    wake = NULL;
    pthread_mutex_unlock(&lock);
}

// Every request comes here, the ones of Discord too. Ours start as one that Discord can send, and become what we want.
static void *poll_call(void *out, Call *call, void **context) {
    static const struct { void (*drop)(void *); size_t size, align; int (*poll)(void *, void **); } task = {stop, 0, 1, run};
    Request *mine = current;
    current = NULL;
    if (!mine) {
        last_api = call->api;
        if (!is_running && !atomic_exchange(&is_running, 1)) ((void (*)(void *, const void *, const void *))functions[RUN].original)(NULL, &task, &task);
    } else if (!call->state) call->path = mine->path, call->path_len = strlen(mine->path), call->method = mine->method, call->body = mine->body.words[0] == KIND(NOTHING) ? NULL : &mine->body;
    void *result = ((void *(*)(void *, Call *, void **))functions[CALL].original)(out, call, context);
    if (mine && *(const int64_t *)out != PENDING) finish(mine, out);
    return result;
}

static int api_place(const Client *client) {
    static atomic_int place;
    ptrdiff_t distance = last_api - client->at;
    if (!place && distance > 0 && distance < 0x4000) place = distance;
    return place;
}

static int read_client(char *at, Client *client) {
    *client = (Client){at, rustcord_user(*(char **)(at + state_place) + 0x20)};
    return client->user && api_place(client);
}

int rustcord_shown_client(void *window, void *app, Client *client) {
    return launched && read_client(*(char **)(((char *(*)(void *, void *))functions[WINDOW_STATE].original)(window, app) + 0x20), client);
}

int rustcord_clients(void *app, Client clients[16]) {
    void *all = all_clients ? all_clients(app) : NULL;
    int count = 0;
    for (uint64_t key = 0; all && key < 64 && count < 16; key++) {
        char *entry = find_client(all, key);
        if (entry && read_client(*(char **)(entry + 0x20), &clients[count])) count++;
    }
    return count;
}

int rustcord_request(const Client *client, int method, const char *path, const char *json, AnswerHandler answer, void *data) {
    Request *request = launched && api_place(client) ? calloc(1, sizeof *request) : NULL;
    if (!request) return 0;
    *request = (Request){.client = *client, .path = strdup(path), .method = method, .future = calloc(1, launched->size), .answer = answer, .data = data};
    if (!request->path || !request->future || !read_json(request, json ? (Span){json, strlen(json)} : (Span){"null", 4}, &request->body)) { forget(request); return 0; }
    *(char **)request->future = client->at + api_place(client); // What follows is its state: 0.
    atomic_fetch_add((atomic_size_t *)client->at, 1);
    pthread_mutex_lock(&lock);
    request->next = incoming, incoming = request;
    if (wake) ((void (*)(const void *))wake[2])(wake_data);
    pthread_mutex_unlock(&lock);
    return 1;
}

void rustcord_show(int is_error, const char *icon, const char *text) {
    size_t size = strlen(text) + 1;
    Message *message = malloc(sizeof *message + size), **last = &messages;
    if (!message) return;
    *message = (Message){NULL, is_error, is_error ? NO_ICON : rustcord_icon(icon)};
    memcpy(message->text, text, size);
    message->text[text_len(message->text)] = 0; // It may have been cut in the middle of a character.
    pthread_mutex_lock(&lock);
    while (*last) last = &(*last)->next;
    *last = message;
    is_waiting = 1;
    pthread_mutex_unlock(&lock);
}

int rustcord_is_showing(void) { return is_waiting; }

// Discord hides them after a few seconds, so they wait until someone uses its window.
static void show_messages(void *app) {
    static const uint64_t every_window = 0;
    pthread_mutex_lock(&lock);
    Message *message = messages;
    messages = NULL;
    pthread_mutex_unlock(&lock);
    for (; message; message = message->next) { // Phoenix can use the text at any time, so it is never freed.
        Shown shown;
        new_message(&shown, &(Text){0x18, message->text, strlen(message->text)});
        shown.kind = message->is_error ? 2 : 0;
        if (message->icon != NO_ICON) shown.icon = message->icon;
        add_message(&every_window, app, &shown);
    }
    is_waiting = 0;
}

// What it gives is in two registers, so on Windows this one ends with a jump to it, which keeps both.
static SYSTEM(Pair, void) receive_input(void *window, const void *input) {
    last_input = seconds();
    SYSTEM(, __attribute__((musttail))) return ((SYSTEM(Pair, void) (*)(void *, const void *))functions[RECEIVE_INPUT].original)(window, input);
}

// Runs very often, on the thread of the window.
static void finish_update(void *app) {
    if (is_waiting && seconds() - last_input < 3) show_messages(app);
    rustcord_check_sessions(app);
    ((void (*)(void *))functions[FINISH_UPDATE].original)(app);
}

// The table that follows some code, which gives it to its caller.
__attribute__((no_sanitize("address")))
static const Future *given(const unsigned char *code) {
    int32_t distance;
    for (int i = 0; code && i < 0x58; i++)
        if (code[i] == 0x48 && code[i + 1] == 0x8d && code[i + 2] == 0x15) return memcpy(&distance, code + i + 3, 4), (const Future *)(code + i + 7 + distance);
    return NULL;
}

// Whether what is launched makes a call to the server, that it then waits for.
__attribute__((no_sanitize("address")))
static int is_call(const Future *future) {
    static const char starts[] = SYSTEM("\x41\x56\x53", "\x55\x56\x57"); // Of the function that keeps the call in memory.
    const Function code = {.original = (void *)future->poll};
    for (int i = 0; i < 0x200; i++) {
        const unsigned char *called = ((unsigned char *)future->poll)[i] == SYSTEM(0xff, 0xe8) ? rustcord_called(&code, i) : NULL;
        const Future *call = called && !memcmp(called, starts, 3) ? given(called) : NULL;
        if (call && (void *)call->poll == functions[CALL].original) return 1;
    }
    return 0;
}

void rustcord_start_client(void) {
    static const char plugins[] = "NewSessions and ProfilePresets";
    if (rustcord_find(plugins, functions, FUNCTIONS)) return;
    for (int i = LAUNCH; i < FINISH_UPDATE && functions[i].original && !launched; i++) {
        const Future *future = given(rustcord_called(&functions[i], 0x19));
        if (future && is_call(future)) launched = future;
    }
    state_place = rustcord_number(&functions[READ_STATE], STATE_PLACE);
    find_client = rustcord_called(&functions[CLIENT], SYSTEM(0x1f, 0x20));
    new_message = rustcord_called(&functions[SHOW], SYSTEM(0x2f, 0x31)), add_message = rustcord_called(&functions[SHOW], 0x43);
    if (!functions[RUN].original || !launched || !state_place || !find_client || !new_message || !add_message) { launched = NULL, rustcord_missing(plugins, "start a request"); return; }
    all_clients = rustcord_called(&functions[CLIENT], SYSTEM(0xe, 0x10));
    rustcord_replace(functions, FUNCTIONS);
}
