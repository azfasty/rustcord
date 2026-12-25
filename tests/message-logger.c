#include "../plugins/message-logger.c"
#include <assert.h>
#include <sys/stat.h>
#include <sys/wait.h>

int rustcord_enabled[PLUGINS] = {[MESSAGE_LOGGER] = 1};
static int is_new; // The two versions of Discord that it knows keep things in different places.
int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin; for (int n = 0; n < count; n++) list[n].original = &is_new; return 0; }
int rustcord_number(const Function *function, const char *code);
int rustcord_icon(const char *name) { return strcmp(name, "Eye") ? 0x88 : 0x11f; }
void rustcord_replace(Function *list, int count) { (void)list, (void)count; }
EventHandler rustcord_on(const char *event, EventHandler handler);
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; abort(); }

#define R RED_MARK
#define G GRAY_MARK
#define OTHER "\"author\":{\"id\":\"9\"}"

int rustcord_number(const Function *function, const char *code) {
    if (function == &rustcord_functions[DROP_IDS]) return is_new ? 0x5080 : 0x3c80;
    assert(function == &rustcord_functions[COMMIT] && *code);
    return is_new ? 0xc4834920 : 0xc4834918; // What follows is the next instruction.
}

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
static void *never(void *out, void *state, Event *event, void *extra) { (void)out, (void)state, (void)event, (void)extra; abort(); }
static struct { const char *name; size_t len; EventHandler handler; } table[] = {
    {"MESSAGE_CREATE", 14, fake}, {"MESSAGE_DELETE", 14, never}, {"MESSAGE_DELETE_BULK", 19, never}, {"MESSAGE_UPDATE", 14, fake},
};
EventHandler rustcord_on(const char *event, EventHandler handler) {
    int i = 0;
    while (strcmp(table[i].name, event)) i++;
    EventHandler before = table[i].handler;
    table[i].handler = handler;
    return before;
}
static void send(int i, const char *json) {
    Event event = {table[i].name, strlen(table[i].name), json, strlen(json)};
    table[i].handler(NULL, NULL, &event, NULL);
    assert(event.name == table[i].name && event.json == json);
}
static void parse(const char *json) { parse_hook(NULL, json, strlen(json), NULL, NULL, NULL); }
static void expect(const char *text) {
    if (strstr(last, text)) return;
    fprintf(stderr, "expected %s\n     got %s\n", text, last);
    abort();
}

static char fake_state[32];
static void fake_lock(char *guard) { *(void **)(guard + (is_new ? 0x20 : 0x18)) = fake_state; }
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
    static uint64_t window[0x5588 / 8], ids[10] = {0, 1, 0, 0, 0, 5, 83886080};
    uint64_t *stack = window + (is_new ? 0x5080 : 0x3c80) / 8;
    memcpy(stack, ids, sizeof ids);
    stack[0x500 / 8] = 2;
    if (elsewhere) stack[0] = (uint64_t)ids, stack[1] = 2, stack[0x500 / 8] = 33;
    ORIGINAL(PAINT_IMAGE) = fake_paint;
    paint_image((char *)window, (float[]){0, 0, width, 10}, NULL, NULL, NULL, 0, 0);
    return painted;
}
// An element with a red text, laid out with other elements inside.
static int layouts;
static Size fake_layout(char *element, size_t a, size_t b, size_t c, size_t d, size_t e, double f, double g) {
    Runs *runs = (Runs *)(element + 0xd0);
    assert(a == 1 && b == 2 && c == 3 && d == 4 && e == 5 && runs->runs[0].color[2] == 0.61f);
    if (!layouts++) text_layout(element, a, b, c, d, e, f, g);
    return (Size){f, g};
}
static void fake_grow(Vec *menu) {
    menu->capacity += 2;
    assert((menu->items = realloc(menu->items, menu->capacity * ITEM_SIZE)));
}
static void fake_new_item(void *item, Text *text, int a, int b) { (void)a, (void)b; memcpy(item, text, sizeof *text); }
static const char *label(const Vec *menu, size_t n) { return ((Text *)(menu->items + n * ITEM_SIZE + 0x20))->at; }
static void fake_message_menu(Vec *out, const uint64_t *view, void *target, char *global, void *a, void *b, float width) {
    (void)view, (void)target, (void)global, (void)a, (void)b;
    assert(width == 2.5f);
    *out = (Vec){0};
}
static char *fake_global(void *context) { return context; }
static void fake_user_menu(Vec *out, void *a, size_t b, void *c, const uint64_t *user, void *context, void *(**list)(void *)) {
    (void)a, (void)b, (void)c, (void)user, (void)context, (void)list;
    *out = (Vec){0};
    fake_grow(out);
    out->len = 2;
    for (int i = 0; i < 2; i++) *(Text *)(out->items + i * ITEM_SIZE + 0x20) = (Text){0x18, i ? "Mute" : "Mark As Read", 4};
}
static void fake_notify(void *handle, const uint64_t *event) { (void)handle; assert(event[0] == 9 && event[1] == 5); }

static char drawn[256];
static size_t fake_draw_letters(void *window, Letters *letters) {
    (void)window;
    sprintf(drawn + strlen(drawn), ":%.2f:%g]", letters->runs[0].color[2], letters->runs[1].color[1]);
    return 5;
}
static void fake_draw_words(Paragraph *paragraph, void *window, void *context) {
    (void)context;
    Decoration runs[2] = {{.color = {0.67f, 0.07f, 0.94f, 1}}, {.color = {0.6f, 1, 0.8f, 1}}};
    Letters letters = {.runs = runs, .count = 2};
    sprintf(drawn + strlen(drawn), "[%zu,%zu", paragraph->words->len, paragraph->clipped->len);
    assert(draw_letters(window, &letters) == 5 && letters.runs == runs && runs[0].color[2] == 0.94f);
}
static Word word(uint32_t kind, const char *text) {
    Word word = {.kind = kind};
    word.text[0] = strlen(text);
    memcpy(word.text + 1, text, strlen(text));
    return word;
}

static void test(void) {
    char dir[] = "/tmp/rustcord-test-XXXXXX", path[256];
    assert(mkdtemp(dir));
    setenv("XDG_CONFIG_HOME", dir, 1);
    snprintf(path, sizeof path, "%s/discord", dir);
    assert(!mkdir(path, 0700));
    strcat(path, "/phoenix");
    assert(!mkdir(path, 0700));
    strcat(path, "/accounts.json");
    FILE *file = fopen(path, "w");
    fputs("[{\"id\":\"7\"}]", file);
    fclose(file);
    rustcord_start_message_logger();
    assert(ORIGINAL(COMMIT) && ORIGINAL(PAINT_IMAGE));
    ORIGINAL(PARSE) = fake_parse;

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
    parse("{\"id\":\"419430400\",\"content\":\"ours " R "\"}"); // What we wrote comes back.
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
        parse_hook(NULL, exact, strlen(broken[i]), NULL, NULL, NULL);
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
    char element[0xf8];
    ORIGINAL(TEXT_LAYOUT) = fake_layout;
    memcpy(element + 0xd0, &(Runs){&runs[1], 1}, sizeof(Runs));
    memcpy(element + 0xe0, &(Text){0x18, "c" R, 1 + strlen(R)}, sizeof(Text));
    Size size = text_layout(element, 1, 2, 3, 4, 5, 6, 7);
    assert(layouts == 2 && size.a == 6 && size.b == 7 && ((Runs *)(element + 0xd0))->runs == &runs[1] && runs[1].color[2] == 1);
    text.len = 1;
    assert(rustcord_runs((unsigned char *)&text, runs, 2).runs == runs);

    // Word by word: a red line, one without a mark and a gray one. Links keep their color.
    ORIGINAL(DRAW_WORDS) = fake_draw_words;
    ORIGINAL(DRAW_LETTERS) = fake_draw_letters;
    Word list_of_words[] = {word(TEXT_WORD, "a" R), word(0, ""), word(NEW_LINE, ""), word(TEXT_WORD, "b"), word(NEW_LINE, ""), word(NEW_LINE, ""), word(TEXT_WORD, "c"), word(TEXT_WORD, G)};
    Vec words_of = {8, (char *)list_of_words, 8}, clipped = {3, "\0\0\1", 3};
    Paragraph paragraph = {&words_of, &clipped};
    draw_words(&paragraph, NULL, NULL);
    assert(paragraph.words == &words_of && paragraph.clipped == &clipped && !line_color);
    assert(!strcmp(drawn, "[3,3:0.61:1][2,0:0.94:1][1,0:0.94:1][2,0:0.51:1]"));
    words_of.len = 0;
    *drawn = 0;
    draw_words(&paragraph, NULL, NULL);
    assert(!strcmp(drawn, "[0,3:0.94:1]"));

    // Buttons and images: hide, show, clear.
    ORIGINAL(LOCK) = fake_lock;
    ORIGINAL(LOOKUP) = fake_lookup;
    ORIGINAL(DISPATCH) = fake_dispatch;
    ORIGINAL(COMMIT) = fake_commit;
    ORIGINAL(NOTIFY) = fake_notify;
    on_delete = fake;
    parse("{\"id\":\"83886080\",\"content\":\"red\"}");
    assert(!is_gray(0, 100));
    send(1, "{\"id\":\"83886080\",\"channel_id\":\"5\"}");
    assert(is_gray(0, 100) && is_gray(1, 100) && !is_gray(0, 48));
    // Their menus.
    ORIGINAL(MESSAGE_MENU) = fake_message_menu;
    ORIGINAL(USER_MENU) = fake_user_menu;
    ORIGINAL(NEW_ITEM) = fake_new_item;
    ORIGINAL(GROW) = fake_grow;
    ORIGINAL(GLOBAL) = fake_global;
    for (int n = 0; n < FUNCTIONS; n++) if (!ORIGINAL(n)) ORIGINAL(n) = fake; // Not called.
    Vec menu;
    char global[0x28] = {0};
    message_menu(&menu, (uint64_t[20]){[18] = 5, [19] = 83886080}, NULL, global, NULL, NULL, 2.5f);
    assert(menu.len == 2 && !strcmp(label(&menu, 0), "Toggle Deleted Highlight") && !strcmp(label(&menu, 1), "Clear Message History"));
    assert(*(uint16_t *)(menu.items + 0x20 + 0x1d8) == 0x11f && *(uint16_t *)(menu.items + ITEM_SIZE + 0x20 + 0x1d8) == 0x88);
    free(menu.items);
    message_menu(&menu, (uint64_t[20]){[19] = 1}, NULL, global, NULL, NULL, 2.5f);
    assert(!menu.len);
    void *(*list[5])(void *) = {[4] = (void *(*)(void *))fake_global};
    user_menu(&menu, NULL, 1, NULL, (uint64_t[23]){1, 5}, global, list);
    assert(menu.len == 3 && !strcmp(label(&menu, 0), "Mark As Read") && !strcmp(label(&menu, 1), "Clear Message Log") && !strcmp(label(&menu, 2), "Mute"));
    free(menu.items);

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

    // Without the highlight, old versions stay.
    parse("{\"id\":\"88080384\",\"content\":\"one\"," OTHER "}");
    send(3, "{\"id\":\"88080384\",\"channel_id\":\"5\",\"content\":\"two\",\"edited_timestamp\":\"t\"," OTHER "}");
    message_menu(&menu, (uint64_t[20]){[18] = 5, [19] = 88080384}, NULL, global, NULL, NULL, 2.5f);
    assert(menu.len == 1 && !strcmp(label(&menu, 0), "Clear Message History"));
    free(menu.items);
    send(1, "{\"id\":\"88080384\",\"channel_id\":\"5\"}");
    expect("\"content\":\"one " G "(edited)" G "\\ntwo " R "\"}");
    on_click((size_t[]){TOGGLE, 88080384});
    expect("\"content\":\"one " G "(edited)" G "\\ntwo\"}");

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

    unlink(path);
    for (int i = 0; i < 3; i++) *strrchr(path, '/') = 0, rmdir(path);
}

int main(void) {
    for (; is_new < 2; is_new++) {
        int status;
        pid_t pid = fork();
        if (!pid) test(), exit(0);
        assert(waitpid(pid, &status, 0) == pid && !status);
    }
    puts("TEST_MESSAGE_LOGGER_OK");
}
