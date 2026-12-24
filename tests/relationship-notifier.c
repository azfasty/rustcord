#include <unistd.h>
#define sleep(seconds) usleep((seconds) * 25000)
#include "../plugins/relationship-notifier.c"
#include <assert.h>

int rustcord_enabled[PLUGINS] = {[RELATIONSHIP_NOTIFIER] = 1};
static int place, not_found, absent, missing, replaced;
int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin; assert(list == functions && count == 2); return not_found; }
void rustcord_replace(Function *list, int count) { assert(list == functions && count == 2); replaced++; }
int rustcord_number(const Function *function, const char *code) { assert(function == &functions[1] && *code); return place; }
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; missing++; }
static char folder[] = "/tmp/rustcord-test-XXXXXX";
void rustcord_know_session(const char *ready, size_t len) { (void)ready, (void)len; }
void rustcord_path(char out[4096], const char *name) { snprintf(out, 4096, "%s/%s", folder, name); }

static char told[4096];
static pthread_mutex_t telling = PTHREAD_MUTEX_INITIALIZER;
void rustcord_notify(const char *text) {
    pthread_mutex_lock(&telling);
    snprintf(told + strlen(told), sizeof told - strlen(told), "%s|", text);
    pthread_mutex_unlock(&telling);
}
static void expect(const char *expected) { // News come from other threads.
    for (int i = 0; i < (*expected ? 2000 : 120); i++) {
        pthread_mutex_lock(&telling);
        int same = !strcmp(told, expected);
        pthread_mutex_unlock(&telling);
        if (same && *expected) { *told = 0; return; }
        usleep(1000);
    }
    if (!strcmp(told, expected)) return;
    fprintf(stderr, "expected %s\n     got %s\n", expected, told);
    abort();
}

static int handled;
static uint64_t state[7] = {[6] = 1}; // Of the first account.
static void *original(void *out, void *s, Event *event, void *extra) { assert(s == state && extra == told && event->json_len); handled++; return out; }
EventHandler rustcord_on(const char *event, EventHandler handler) { assert(handler == on_event); return absent && !strcmp(event, "GUILD_DELETE") ? NULL : original; }
static void event(const char *name, const char *json) {
    size_t len = strlen(json);
    char *exact = malloc(len); // Not terminated: reading past the end is an error.
    memcpy(exact, json, len);
    int before = handled, out;
    assert(on_event(&out, state, &(Event){name, strlen(name), exact, len}, told) == &out && handled == before + 1);
    free(exact);
}

static int read_count;
static void *fake_read(void *out, Source *source) { (void)source; read_count++; return out; }
static void connect_with(const char *json) {
    size_t len = strlen(json);
    char *exact = malloc(len + !len);
    memcpy(exact, json, len);
    int out;
    assert(read_ready(&out, &(Source){.json = {exact, len}}) == &out);
    free(exact);
}

typedef struct { Request start; char unknown[0xb0]; char started; } Longer;
static int sent;
static void *fake_send(void *out, Request *request, void *context) { (void)request, (void)context; sent++; return out; }
static void request(int method, int is_started, const char *url) {
    size_t len = strlen(url);
    char *exact = malloc(len);
    memcpy(exact, url, len);
    int before = sent;
    assert(!send_request(NULL, (Request *)&(Longer){{.url = exact, .len = len, .method = method}, {0}, is_started}, NULL) && sent == before + 1);
    free(exact);
}

static void file_is(const char *user, const char *expected) {
    char path[4096], text[4096] = {0};
    snprintf(path, sizeof path, "%s/relationships-%s.txt", folder, user);
    FILE *file = fopen(path, "r");
    if (file) assert(fread(text, 1, sizeof text - 1, file) < sizeof text - 1), fclose(file);
    if (!strcmp(text, expected)) return;
    fprintf(stderr, "expected %s\n     got %s\n", expected, text);
    abort();
}
static void check_text(const char *json, const char *expected) {
    char *text = read_line((Span){json, strlen(json)});
    assert(expected ? text && !strcmp(text, expected) : !text);
    free(text);
}

#define READY(user, friends, servers, groups) "{\"v\":9,\"user\":{\"id\":\"" user "\"},\"users\":[" \
    "{\"id\":\"11\",\"username\":\"alice1\",\"global_name\":\"Alice\"},{\"id\":\"12\",\"username\":\"bob\",\"global_name\":null}," \
    "{\"id\":\"13\",\"username\":\"carol\",\"global_name\":\"Carol\"}]," \
    "\"relationships\":[" friends "],\"guilds\":[" servers "],\"private_channels\":[" groups "]}"
#define ALICE "{\"id\":\"11\",\"type\":1}"
#define BOB "{\"id\":\"12\",\"type\":1}"
#define SERVER_1 "{\"id\":\"21\",\"properties\":{\"name\":\"One\"}}"
#define SERVER_2 "{\"id\":\"22\",\"name\":\"Two\"}"
#define GROUP_1 "{\"id\":\"31\",\"type\":3,\"name\":\"Team\",\"recipient_ids\":[\"11\"]}"
#define GROUP_2 "{\"id\":\"32\",\"type\":3,\"name\":null,\"recipient_ids\":[\"12\",\"11\"]}"
#define ALL READY("1", ALICE "," BOB ",{\"id\":\"13\",\"type\":3},{\"id\":\"14\",\"type\":2}", SERVER_1 "," SERVER_2, GROUP_1 "," GROUP_2 ",{\"id\":\"33\",\"type\":1,\"recipient_ids\":[\"11\"]}")
#define ALL_FILE "f 11 Alice (alice1)\nf 12 bob\nr 13 Carol\ns 21 One\ns 22 Two\ng 31 Team\ng 32 Alice, bob\n"

int main(void) {
    size_t none = 1;
    assert(!rustcord_servers(0, &none) && !none), none = 1;
    assert(!rustcord_servers(1, &none) && !none);
    assert(mkdtemp(folder));
    functions[0].original = fake_read, functions[1].original = fake_send;
    rustcord_start_relationship_notifier();
    assert(!replaced && missing == 1);
    place = offsetof(Longer, started), missing = 0;
    rustcord_start_relationship_notifier();
    assert(replaced == 1 && !missing);

    check_text("\"a\\n\\\"b\\\\\\/\\u00e9\\u20ac\\ud83d\\ude00\\t\"", "a \"b\\/\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80 ");
    check_text("\"\\u12\"", "12"), check_text("\"\\ud83d\"", "\xed\xa0\xbd"), check_text("\"\\u0000\\u001f\"", "  "), check_text("\"\"", "");
    check_text("null", NULL), check_text("", NULL);

    // The first time, it only learns.
    connect_with(ALL);
    expect("");
    file_is("1", "f 11 Alice (alice1)\nf 12 bob\nr 13 Carol\ng 31 Team\ng 32 Alice, bob\ns 21 One\ns 22 Two\n");
    connect_with(ALL);
    expect("");

    // What others do.
    event("RELATIONSHIP_REMOVE", "{\"id\":\"11\",\"type\":1}");
    expect("Alice (alice1) removed you from their friends.|");
    event("RELATIONSHIP_REMOVE", "{\"id\":\"11\",\"type\":1}"); // Twice.
    event("RELATIONSHIP_REMOVE", "{\"id\":\"99\",\"type\":1}");
    event("GUILD_DELETE", "{\"id\":\"21\",\"unavailable\":true}");
    expect("");
    event("RELATIONSHIP_REMOVE", "{\"id\":\"13\",\"type\":3}");
    expect("Carol took back their friend request.|");
    event("GUILD_DELETE", "{\"id\":\"21\",\"unavailable\":false}");
    expect("You were removed from the server One.|");
    event("CHANNEL_DELETE", "{\"id\":\"32\",\"type\":3}");
    expect("You were removed from the group Alice, bob.|");
    event("CHANNEL_DELETE", "{\"id\":\"40\",\"type\":0}");
    expect("");

    // What you do, with the request before or after the event.
    request(DELETE, 0, "https://discord.com/api/v9/users/@me/relationships/12");
    event("RELATIONSHIP_REMOVE", "{\"id\":\"12\",\"type\":1}");
    request(DELETE, 0, "https://discord.com/api/v9/channels/31?silent=1");
    event("CHANNEL_DELETE", "{\"id\":\"31\",\"type\":3}");
    expect("");
    file_is("1", "s 22 Two\n");
    request(DELETE, 1, "https://discord.com/api/v9/users/@me/guilds/22"); // Not the start of a request, not a removal, and no number.
    request(1, 0, "https://discord.com/api/v9/guilds/22");
    request(DELETE, 0, "https://discord.com/api/v9/guilds/"), request(DELETE, 0, "22"), request(DELETE, 0, "x/22?a=22");
    for (int i = 0; i < 32; i++) request(DELETE, 0, "x/5"); // Old ones are forgotten.
    event("GUILD_DELETE", "{\"id\":\"22\"}");
    expect("You were removed from the server Two.|");
    file_is("1", "");

    // New ones, and new names.
    event("RELATIONSHIP_ADD", "{\"id\":\"15\",\"type\":3,\"user\":{\"id\":\"15\",\"username\":\"Dan\",\"global_name\":\"dan\"}}");
    event("RELATIONSHIP_ADD", "{\"id\":\"15\",\"type\":1}");
    event("RELATIONSHIP_ADD", "{\"id\":\"16\",\"type\":1,\"user\":{\"id\":\"16\",\"username\":\"eve\"}}");
    event("RELATIONSHIP_ADD", "{\"id\":\"16\",\"type\":2,\"user\":{\"id\":\"16\",\"username\":\"eve\"}}"); // Blocked.
    event("GUILD_CREATE", "{\"id\":\"23\",\"joined_at\":\"2025\",\"properties\":{\"name\":\"Three\"}}");
    event("GUILD_CREATE", "{\"id\":\"24\",\"joined_at\":null,\"properties\":{\"name\":\"Looked at\"}}");
    event("GUILD_UPDATE", "{\"id\":\"23\",\"name\":\"New three\"}"), event("GUILD_UPDATE", "{\"id\":\"24\",\"name\":\"Looked at\"}");
    event("CHANNEL_CREATE", "{\"id\":\"34\",\"type\":3,\"name\":null,\"recipients\":[{\"username\":\"a\"},{\"username\":\"b\",\"global_name\":\"B\"}]}");
    event("CHANNEL_CREATE", "{\"id\":\"35\",\"type\":3,\"name\":\"\"}"), event("CHANNEL_CREATE", "{\"id\":\"36\",\"type\":0,\"name\":\"general\"}");
    event("CHANNEL_UPDATE", "{\"id\":\"35\",\"type\":3,\"name\":\"Named\"}"), event("CHANNEL_UPDATE", "{\"id\":\"35\",\"type\":3,\"name\":null}");
    expect("");
    file_is("1", "f 15 dan\ns 23 New three\ng 34 a, B\ng 35 Named\n");

    // Another account, then what happened to the first one meanwhile.
    connect_with(READY("2", BOB, SERVER_1, ""));
    file_is("2", "f 12 bob\ns 21 One\n");
    file_is("1", "f 15 dan\ns 23 New three\ng 34 a, B\ng 35 Named\n");

    // Both stay connected, and each has its own events.
    size_t count;
    uint64_t *servers = rustcord_servers(1, &count);
    assert(count == 1 && *servers == 23), free(servers);
    servers = rustcord_servers(2, &count);
    assert(count == 1 && *servers == 21), free(servers);
    event("GUILD_DELETE", "{\"id\":\"21\"}"), event("RELATIONSHIP_REMOVE", "{\"id\":\"12\",\"type\":1}"); // The first one does not have them.
    event("GUILD_CREATE", "{\"id\":\"25\",\"joined_at\":\"2025\",\"name\":\"Five\"}");
    expect("");
    state[6] = 2;
    event("RELATIONSHIP_REMOVE", "{\"id\":\"12\",\"type\":1}");
    expect("bob removed you from their friends.|");
    file_is("2", "s 21 One\n");
    file_is("1", "f 15 dan\ns 23 New three\ng 34 a, B\ng 35 Named\ns 25 Five\n");
    assert(!missing);
    state[6] = 3, event("GUILD_DELETE", "{\"id\":\"21\"}"), assert(missing == 1); // Nobody that connected: said once.
    state[6] = 0, event("GUILD_DELETE", "{\"id\":\"21\"}"), assert(missing == 1), missing = 0;
    expect("");
    state[6] = 1, event("GUILD_DELETE", "{\"id\":\"25\"}");
    expect("You were removed from the server Five.|");
    connect_with(READY("1", "{\"id\":\"15\",\"type\":1}", "{\"id\":\"23\",\"data_mode\":\"partial\",\"properties\":null}", ""));
    expect("You are no longer in the group a, B.\nYou are no longer in the group Named.|");
    file_is("1", "f 15 dan\ns 23 New three\n"); // Names stay when Discord does not repeat them.
    request(DELETE, 0, "x/15");
    connect_with(READY("1", "", "", ""));
    expect("You are no longer in the server New three.|");
    file_is("1", "");

    // Not everything is there, or it is cut short.
    connect_with(ALL);
    expect("");
    const char *const bad[] = {"", "{", "[]", "{}", "{\"user\":{\"id\":\"1\"}}", "{\"user\":{\"id\":\"1\"},\"relationships\":[],\"guilds\":[]}", "{\"user\":{\"id\":\"1\"},\"relationships\":null,\"guilds\":null,\"private_channels\":null}", "{\"user\":{\"id\":5},\"relationships\":[],\"guilds\":[],\"private_channels\":[]}"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) connect_with(bad[i]);
    static const char all[] = ALL;
    for (size_t len = 0; len < sizeof all - 1; len++) {
        char *cut = strndup(all, len);
        connect_with(cut);
        free(cut);
    }
    const char *const odd[] = {"{\"id\":\"11\"}", "{\"id\":11}", "{\"id\":\"\"}", "[", "{\"id\":\"11"};
    for (size_t i = 0; i < 2 * EVENTS; i++) if (strcmp(events[i % EVENTS].name + strlen(events[i % EVENTS].name) - 6, "REMOVE") && !strstr(events[i % EVENTS].name, "DELETE")) event(events[i % EVENTS].name, odd[i % 5]);
    expect("");
    const List *known = &account(1)->known;
    assert(known->count == 6); // Alice had no type, so she is not a friend anymore.
    servers = rustcord_servers(1, &count);
    assert(servers && count && count < known->count);
    for (size_t i = 0; i < count; i++) assert(find(known, servers[i])->kind == SERVER);
    free(servers);

    // More accounts than there are places.
    for (char user = 'a'; user < 'a' + 20; user++) {
        char json[] = READY("100", "", SERVER_1, "");
        json[21] = '1' + (user - 'a') / 10, json[22] = '0' + (user - 'a') % 10;
        connect_with(json);
    }
    assert(account(230) == &accounts[15] && !account(240) && account(1)->known.count == 6);
    servers = rustcord_servers(240, &count), assert(!servers && !count);
    expect("");

    // Off: nothing is told or kept.
    rustcord_enabled[RELATIONSHIP_NOTIFIER] = 0;
    event("GUILD_DELETE", "{\"id\":\"21\"}");
    connect_with(READY("1", BOB, "", ""));
    file_is("1", "");
    rustcord_enabled[RELATIONSHIP_NOTIFIER] = 1;
    connect_with(READY("1", "", "", ""));
    expect("You are no longer friends with bob.|");

    absent = 1;
    rustcord_start_relationship_notifier();
    assert(replaced == 1 && missing == 1);
    not_found = 1;
    rustcord_start_relationship_notifier();
    assert(replaced == 1 && missing == 1 && read_count > 400);
    char command[64];
    snprintf(command, sizeof command, "rm -r %s", folder);
    assert(!system(command));
    puts("TEST_RELATIONSHIP_NOTIFIER_OK");
}
