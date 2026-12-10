#include "plugins/message-logger.c"
#include <assert.h>
#include <sys/stat.h>

int rustcord_enabled[PLUGINS] = {[MESSAGE_LOGGER] = 1};

#define R RED_MARK
#define G GRAY_MARK
#define OTHER "\"author\":{\"id\":\"9\"}"

static char last[8192];
static int calls;
static void *fake(void *out, void *state, Event *event, void *extra) {
    (void)out, (void)state, (void)extra;
    snprintf(last, sizeof last, "%.*s %.*s", (int)event->name_len, event->name, (int)event->json_len, event->json);
    calls++;
    return NULL;
}
static void *fake_parse(void *out, const char *json, size_t len, void *a, void *b, void *c) {
    (void)json, (void)len, (void)a, (void)b, (void)c;
    return out;
}
static Entry table[] = {
    {"MESSAGE_CREATE", 14, fake}, {"MESSAGE_DELETE", 13, NULL}, {"MESSAGE_DELETE_BULK", 18, NULL}, {"MESSAGE_UPDATE", 14, fake},
};
static void send(int i, const char *json) {
    Event event = {table[i].name, strlen(table[i].name), json, strlen(json)};
    ((Entry *volatile)table)[i].handler(NULL, NULL, &event, NULL);
    assert(event.name == table[i].name && event.json == json);
}
static void parse(const char *json) { rustcord_parse(NULL, json, strlen(json), NULL, NULL, NULL); }
static void expect(const char *text) {
    if (strstr(last, text)) return;
    fprintf(stderr, "expected %s\n     got %s\n", text, last);
    abort();
}

static char fake_state[32];
static void fake_lock(char *guard) { *(void **)(guard + 0x18) = fake_state; }
static void fake_lookup(void *event, const char *name, size_t len) { memcpy(event, &(struct { const char *n; size_t l; }){name, len}, 16); }
static void fake_dispatch(int64_t *result, void *state, Event *lookup, const char *json, size_t len) {
    Event event = {lookup->name, lookup->name_len, json, len};
    (lookup->name[8] == 'D' ? delete_hook : update_hook)(NULL, state, &event, NULL);
    result[0] = -2;
}
static void fake_commit(void) {}
static int painted;
static void *fake_paint(void *window, void *bounds, void *a, void *b, void *image, size_t frame, int grayscale) {
    (void)window, (void)bounds, (void)a, (void)b, (void)image, (void)frame;
    painted = grayscale;
    return NULL;
}
// Draws an image inside message 83886080, the window keeping its ids in place or elsewhere.
static int is_gray(int elsewhere, float width) {
    static uint64_t window[0x3e08 / 8], ids[10] = {0, 1, 0, 0, 0, 5, 83886080};
    uint64_t *stack = window + 0x3900 / 8;
    memcpy(stack, ids, sizeof ids);
    stack[0x500 / 8] = 2;
    if (elsewhere) stack[0] = (uint64_t)ids, stack[1] = 2, stack[0x500 / 8] = 33;
    rustcord_originals[PAINT_IMAGE] = fake_paint;
    rustcord_paint_image((char *)window, (float[]){0, 0, width, 10}, NULL, NULL, NULL, 0, 0);
    return painted;
}
static void fake_notify(void *handle, const uint64_t *event) { (void)handle; assert(event[0] == 9 && event[1] == 5); }

int main(void) {
    char dir[] = "/tmp/rustcord-test-XXXXXX", path[256];
    assert(mkdtemp(dir));
    setenv("XDG_DATA_HOME", dir, 1);
    snprintf(path, sizeof path, "%s/discord-phoenix", dir);
    assert(!mkdir(path, 0700));
    strcat(path, "/accounts.json");
    FILE *file = fopen(path, "w");
    fputs("[{\"id\":\"7\"}]", file);
    fclose(file);
    assert(((Entry *volatile)table)[1].len == 14 && ((Entry *volatile)table)[2].len == 19);
    rustcord_originals[PARSE] = fake_parse;

    // Deletion, with special characters.
    parse("{\"author\":{\"id\":\"9\",\"content\":\"no\"},\"content\":\"hey you \\\"b\\\" <@1> x\\n\\n```js\\nx\",\"id\":\"4194304\"}");
    send(1, "{\"id\":\"4194304\",\"channel_id\":\"2\",\"guild_id\":\"3\"}");
    expect("MESSAGE_UPDATE {\"id\":\"4194304\",\"channel_id\":\"2\",\"guild_id\":\"3\",\"content\":\"hey" R "you" R "\\\"b\\\" <@1> x " R "\\n\\n```js\\nx " R "\"}");

    // Edits, then a deletion. Only a real edit adds history.
    parse("{\"id\":\"8388608\",\"content\":\"one\"," OTHER "}");
    send(3, "{\"id\":\"8388608\",\"content\":\"one\",\"edited_timestamp\":\"t\"," OTHER "}");
    assert(!strstr(last, "(edited)"));
    send(3, "{\"id\":\"8388608\",\"content\":\"two\",\"edited_timestamp\":\"t\"," OTHER "}");
    expect("\"content\":\"one " G "(edited)" G "\\ntwo\",\"edited");
    send(3, "{\"id\":\"8388608\",\"content\":\"two\",\"edited_timestamp\":\"t\"," OTHER "}");
    expect("\"content\":\"one " G "(edited)" G "\\ntwo\",\"edited");
    send(1, "{\"id\":\"8388608\",\"channel_id\":\"2\"}");
    expect("\"content\":\"one " G "(edited)" G "\\ntwo " R "\"}");

    // Own messages and bots are shown as they are.
    const char *const plain[] = {"\"author\":{\"id\":\"7\"}", "\"author\":{\"id\":\"9\",\"bot\":true}", "\"x\":1"};
    for (int i = 0; i < 3; i++) {
        char json[256];
        snprintf(json, sizeof json, "{\"id\":\"%d\",\"content\":\"one\",%s}", (3 + i) << 22, plain[i]);
        parse(json);
        snprintf(json, sizeof json, "{\"id\":\"%d\",\"content\":\"two\",\"edited_timestamp\":\"t\",%s}", (3 + i) << 22, plain[i]);
        send(3, json);
        expect(json);
    }

    // What Phoenix parses while it applies our edit is not remembered; unknown and broken messages.
    rewriting = 1;
    parse("{\"id\":\"419430400\",\"content\":\"x\"}");
    rewriting = 0;
    send(1, "{\"id\":\"419430400\",\"channel_id\":\"2\"}");
    expect("\"channel_id\":\"2\",\"embeds\":");
    parse("{\"id\":\"419430400\",\"content\":\"\"}");
    send(1, "{\"id\":\"419430400\",\"channel_id\":\"2\"}");
    expect("\"content\":\"Message" R "deleted " R "\"}");
    calls = 0;
    send(2, "{\"ids\":[\"4194304\",\"8388608\"],\"channel_id\":\"2\"}");
    assert(calls == 2);
    expect("\"id\":\"8388608\"");
    send(2, "{\"ids\":[],\"channel_id\":\"2\"}");
    const char *const broken[] = {"", "{", "{\"id\":\"", "{\"id\":\"1\\", "{\"id\":1,\"ids\":[\"", "[]", "{\"content\":\"a\",\"id\"", "{\"id\":\"5\",\"content\":\"a"};
    for (size_t i = 0; i < sizeof broken / sizeof *broken; i++) {
        char *exact = malloc(strlen(broken[i])); // Not terminated: reading past the end is an error.
        memcpy(exact, broken[i], strlen(broken[i]));
        Event event = {"x", 1, exact, strlen(broken[i])};
        rustcord_parse(NULL, exact, strlen(broken[i]), NULL, NULL, NULL);
        delete_hook(NULL, NULL, &event, NULL);
        bulk_hook(NULL, NULL, &event, NULL);
        update_hook(NULL, NULL, &event, NULL);
        free(exact);
    }

    // Colors: one line gray, one normal, one red, over two runs.
    const char *const words = "a" G "\nbb\nc" R;
    size_t len = strlen(words);
    struct { unsigned char tag[8]; const char *data; size_t len; } text = {{0x18}, words, len};
    Run runs[2] = {{.color = {1, 1, 1, 1}, .len = 9, .rest = "y"}, {.color = {1, 1, 1, 1}, .len = len - 9, .rest = "z"}};
    Runs got = rustcord_runs((unsigned char *)&text, runs, 2);
    assert(got.runs != runs && got.count == 4 && runs[0].color[0] == 1);
    assert(got.runs[0].len == 8 && got.runs[0].color[2] == 0.51f && got.runs[0].rest[0] == 'y');
    assert(got.runs[1].len == 1 && got.runs[2].len == 2 && got.runs[1].color[2] == 1 && got.runs[2].color[2] == 1);
    assert(got.runs[3].len == len - 11 && got.runs[3].color[2] == 0.61f && got.runs[3].rest[0] == 'z');
    Runs again = rustcord_runs((unsigned char *)&text, got.runs, got.count);
    assert(again.runs == got.runs && again.count == got.count);
    text.len = 1;
    assert(rustcord_runs((unsigned char *)&text, runs, 2).runs == runs);

    unlink(path);
    *strrchr(path, '/') = 0;
    rmdir(path);
    rmdir(dir);
    // Buttons and images: hide, show, clear.
    rustcord_originals[LOCK] = fake_lock;
    rustcord_originals[LOOKUP] = fake_lookup;
    rustcord_originals[DISPATCH] = fake_dispatch;
    rustcord_originals[COMMIT] = fake_commit;
    rustcord_originals[NOTIFY] = fake_notify;
    on_delete = fake;
    parse("{\"id\":\"83886080\",\"content\":\"red\"}");
    assert(!is_gray(0, 100));
    send(1, "{\"id\":\"83886080\",\"channel_id\":\"5\"}");
    assert(is_gray(0, 100) && is_gray(1, 100) && !is_gray(0, 48));
    on_click((size_t[]){TOGGLE, 83886080});
    expect("MESSAGE_UPDATE {\"id\":\"83886080\",\"channel_id\":\"5\",\"content\":\"red\"}");
    assert(!is_gray(0, 100));
    on_click((size_t[]){TOGGLE, 83886080});
    expect("\"content\":\"red " R "\"}");
    assert(is_gray(0, 100));
    on_click((size_t[]){CLEAR_CHANNEL, 5});
    expect("MESSAGE_DELETE {\"id\":\"83886080\",\"channel_id\":\"5\"}");
    assert(!is_gray(0, 100));
    int before = calls;
    on_click((size_t[]){CLEAR, 83886080});
    assert(calls == before);

    // Turned off, events reach Phoenix as they are.
    rustcord_enabled[MESSAGE_LOGGER] = 0;
    on_delete_bulk = fake;
    const char *const events[] = {"", "{\"id\":\"83886080\",\"channel_id\":\"5\"}", "{\"ids\":[\"83886080\"],\"channel_id\":\"5\"}", "{\"id\":\"83886080\",\"content\":\"new\",\"edited_timestamp\":\"t\"," OTHER "}"};
    for (int i = 1; i < 4; i++) {
        char expected[256];
        send(i, events[i]);
        snprintf(expected, sizeof expected, "%s %s", table[i].name, events[i]);
        assert(!strcmp(last, expected));
    }

    puts("TEST_C_OK");
}
