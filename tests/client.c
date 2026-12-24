#include "../plugins/client.c"
#include <assert.h>
#include <stdio.h>

static int not_found, missing, replaced;
static unsigned char launch_code[1], other_launch_code[1];
int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin; assert(list == functions && count == FUNCTIONS); return not_found; }
void rustcord_replace(Function *list, int count) { assert(list == functions && count == FUNCTIONS); replaced++; }
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; missing++; }
int rustcord_icon(const char *name) { return !strcmp(name, "Heart") ? 7 : NO_ICON; }
static int checks;
void rustcord_check_sessions(void *app) { assert(app); checks++; }

// How Discord lays out what a function returns: "lea rdx, [table]".
static struct { unsigned char code[0x40]; Future table; } keeper, launcher, bad_launcher;
static unsigned char poll_code[0x200], bad_poll_code[0x200];
static void point(void *code_and_table, const void *poll, size_t size) {
    unsigned char *code = code_and_table;
    int32_t distance = 0x40 - 0x20 - 7;
    memcpy(code, (unsigned char[]){0x41, 0x56, 0x53}, 3);
    memcpy(code + 0x20, (unsigned char[]){0x48, 0x8d, 0x15}, 3), memcpy(code + 0x23, &distance, 4);
    *(Future *)(code + 0x40) = (Future){NULL, size, 8, (void *(*)(void *, void *, void **))poll};
}
static int state_number;
int rustcord_number(const Function *function, const char *code) { assert(function == &functions[READ_STATE] && *code); return state_number; }
Pair rustcord_pair(void *function, const uint64_t with[6]) { return ((Pair (*)(uint64_t))function)(with[0]); }
static void *nothing(void *app) { (void)app; return NULL; }
void *rustcord_called(const Function *function, size_t offset) {
    if (function->original == launch_code) return offset == 0x19 ? launcher.code : NULL;
    if (function->original == other_launch_code) return offset == 0x19 ? bad_launcher.code : NULL;
    if (function->original == poll_code) return offset == 0x123 ? keeper.code : NULL;
    if (function->original == bad_poll_code) return NULL;
    return function == &functions[CLIENT] || function == &functions[SHOW] ? (void *)nothing : NULL;
}

// Discord's side of a request: it starts, waits, then has an answer.
static union { Accepted accepted; Refused refused; int64_t words[32]; } reply;
static char sent[4096], *expected_api;
static int is_slow, launches, drops, tasks;
static void print(const Value *value, FILE *out) {
    const uint64_t *words = value->words;
    if (words[0] == KIND(NOTHING)) fputs("null", out);
    else if (words[0] == KIND(BOOLEAN)) fputs(words[1] ? "true" : "false", out);
    else if (words[0] == KIND(NUMBER)) assert(!words[1]), fprintf(out, "%lu", words[2]);
    else if (words[0] == KIND(STRING)) fprintf(out, "\"%.*s\"", (int)words[3], (char *)words[2]);
    else if (words[0] == KIND(ARRAY)) { fputc('[', out); for (size_t i = 0; i < words[3]; i++) print((Value *)words[2] + i, out), fputc(',', out); fputc(']', out); }
    else {
        assert(words[2] == words[6] && *(unsigned char *)words[3] == 255);
        fputc('{', out);
        for (Entry *entry = (Entry *)words[1]; entry < (Entry *)words[1] + words[2]; entry++) fprintf(out, "%.*s:", (int)entry->name.len, entry->name.at), print(&entry->value, out), fputc(',', out);
        fputc('}', out);
    }
}
static void *real_call(void *out, Call *call, void **context) {
    (void)context;
    if (!call->state) {
        FILE *file = fmemopen(sent, sizeof sent, "w");
        fprintf(file, "%d %.*s ", call->method, (int)call->path_len, call->path);
        if (call->body) print(call->body, file);
        fclose(file);
        assert(call->api == expected_api);
        call->state = 3;
        if (is_slow) { *(int64_t *)out = PENDING; return out; }
    }
    return memcpy(out, &reply, sizeof reply);
}
typedef struct { char *api; Call call; int is_started; } Launched; // What Discord does before and after a request.
static int does_nothing;
static void *launched_poll(void *out, void *self, void **context) {
    Launched *mine = self;
    int64_t result[32];
    if (does_nothing) return out;
    if (!mine->is_started) mine->is_started = 1, mine->call = (Call){.path = "/other", .path_len = 6, .api = mine->api, .method = 1}, launches++;
    poll_call(result, &mine->call, context);
    memset(out, 0, 4096);
    return out;
}
static void launched_drop(void *self) { (void)self; drops++; }
static void spawn(const void *self, const void *task, const void *table) { (void)self; assert(task && table); tasks++; }

static int wakes, clones, waker_data;
static Pair clone(const void *data);
static void wake_up(const void *data) { assert(data == &waker_data); wakes++; }
static const void *const waker_functions[4] = {(void *)clone, NULL, (void *)wake_up, NULL};
static Pair clone(const void *data) { clones++; return (Pair){{(uint64_t)waker_functions, (uint64_t)data}}; }
static void work(void) {
    const void *waker[2] = {waker_functions, &waker_data};
    void *context[1] = {waker};
    assert(run(NULL, context) == 1);
}

static char client_bytes[0x1000];
static int answers;
static Answer last;
static char last_body[256], last_message[256];
static void answered(const Answer *answer, void *data) {
    assert(data == &answers);
    assert(answer->client->at == client_bytes && answer->client->user == 9);
    answers++, last = *answer;
    snprintf(last_body, sizeof last_body, "%.*s", (int)answer->len, answer->len ? answer->json : "");
    snprintf(last_message, sizeof last_message, "%s", answer->message);
}

static uint64_t state_of_client[16];
static const int api_offset = 0x7d0, state_offset = 0x7d8;
static char *entries[3];
static char entry[0x40];
static void *clients_of(void *app) { return app; }
static char *client_at(void *all, uint64_t key) { assert(all); return key < 3 ? entries[key] : NULL; }

static void *state_of_window(void *window, void *app) { assert(app); return window; } // The client is at the same place as in an entry.

static Shown last_shown;
static int shown;
static char shown_text[256];
static void make(Shown *out, const Text *text) { memset(out, 0, sizeof *out); out->icon = 0xffff; assert(text->tag == 0x18); snprintf(shown_text, sizeof shown_text, "%.*s", (int)text->len, text->at); }
static void push(const void *window, void *app, const Shown *message) { assert(!*(const uint64_t *)window && app); last_shown = *message, shown++; }
static int updates;
static void update(void *app) { assert(app); updates++; }
static Pair input(void *window, const void *event) { assert(window && event); return (Pair){{5, 6}}; }

static void check(const char *json, const char *expected) {
    Client client = {client_bytes, 9};
    int before = answers;
    int is_sent = rustcord_request(&client, PATCH, "/x", json, answered, &answers);
    if (!expected) { assert(!is_sent && answers == before); return; }
    assert(is_sent);
    work();
    assert(answers == before + 1);
    if (strcmp(sent, expected)) fprintf(stderr, "expected %s\n     got %s\n", expected, sent), abort();
}

int main(void) {
    // Start.
    functions[CALL].original = real_call, functions[RUN].original = spawn;
    functions[LAUNCH].original = other_launch_code, functions[LAUNCH + 1].original = launch_code;
    functions[FINISH_UPDATE].original = update, functions[RECEIVE_INPUT].original = input;
    point(&keeper, real_call, 0x58), point(&launcher, poll_code, sizeof(Launched)), point(&bad_launcher, bad_poll_code, 100);
    poll_code[0x123] = 0xff, bad_poll_code[0x100] = 0xff;
    not_found = 1;
    rustcord_start_client();
    assert(!replaced && !missing);
    not_found = 0;
    rustcord_start_client();
    assert(!replaced && missing == 1 && !launched);
    Client client = {client_bytes, 9}, found[16];
    assert(!rustcord_request(&client, GET, "/x", NULL, answered, NULL) && !rustcord_clients(&client, found));
    state_number = state_offset;
    rustcord_start_client();
    assert(replaced == 1 && missing == 1 && launched == &launcher.table);
    launcher.table.poll = launched_poll, launcher.table.drop = launched_drop;
    all_clients = clients_of, find_client = client_at, new_message = make, add_message = push;

    // Where a client keeps what sends requests is learned from Discord's own requests.
    *(size_t *)client_bytes = 5;
    *(uint64_t **)(client_bytes + state_offset) = state_of_client;
    state_of_client[4 + 6] = 9;
    *(char **)(entry + 0x20) = client_bytes, entries[2] = entry;
    assert(!rustcord_clients(&client, found));
    int64_t result[32];
    expected_api = client_bytes + api_offset;
    Call own = {.path = "/theirs", .path_len = 7, .api = expected_api, .method = 2};
    reply.accepted = (Accepted){.result = ACCEPTED, .status = 200};
    assert(poll_call(result, &own, NULL) == result && result[0] == ACCEPTED && !strcmp(sent, "2 /theirs ") && tasks == 1);
    own.state = 0;
    poll_call(result, &own, NULL);
    assert(tasks == 1);
    assert(rustcord_clients(&client, found) == 1 && found[0].at == client_bytes && found[0].user == 9);
    functions[WINDOW_STATE].original = state_of_window;
    Client shown_client = {0};
    assert(rustcord_shown_client(entry, &client, &shown_client) && shown_client.at == client_bytes && shown_client.user == 9);
    state_of_client[4 + 6] = 0;
    assert(!rustcord_clients(&client, found) && !rustcord_shown_client(entry, &client, &shown_client)); // Not logged in yet.

    // An answer.
    static const char body[] = "{\"a\": 1}";
    reply.accepted.body = body, reply.accepted.len = sizeof body - 1;
    assert(rustcord_request(&client, GET, "/auth/sessions", NULL, answered, &answers) && !wakes && !answers && *(size_t *)client_bytes == 6);
    work();
    assert(answers == 1 && last.status == 200 && !strcmp(last_body, body) && !*last_message && !strcmp(sent, "1 /auth/sessions "));
    assert(launches == 1 && drops == 1 && clones == 1 && *(size_t *)client_bytes == 5);

    // Two slow ones. The second wakes the task.
    is_slow = 1, reply.accepted.body = NULL, reply.accepted.status = 204;
    assert(rustcord_request(&client, GET, "/1", NULL, answered, &answers) && rustcord_request(&client, GET, "/2", NULL, answered, &answers) && wakes == 2);
    work();
    assert(answers == 1 && drops == 1);
    work();
    assert(answers == 3 && drops == 3 && last.status == 204 && !last.len && clones == 1 && *(size_t *)client_bytes == 5);
    work();
    assert(answers == 3);
    is_slow = 0;

    // Bodies.
    check("null", "8 /x ");
    check("{}", "8 /x {}");
    check("{\"bio\": \"a\\n\\\"b\\\" \\u00e9\\ud83d\\ude00\\/\", \"avatar\":null,\"colors\":[0, 16777215 , []],\"b\":{\"c\":true,\"d\":false}}",
        "8 /x {bio:\"a\n\"b\" \xc3\xa9\xf0\x9f\x98\x80/\",avatar:null,colors:[0,16777215,[],],b:{c:true,d:false,},}");
    const char *const bad[] = {"", "-1", "{\"a\": -1}"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) check(bad[i], NULL);
    char deep[2 * PARTS + 4] = "";
    for (int i = 0; i <= PARTS; i++) deep[i] = '[', deep[PARTS + 1 + i] = ']';
    check(deep, NULL);

    // Refusals, with the deepest message.
    Request holder = {0};
    static const char refusal[] = "{\"message\": \"Invalid Form Body\", \"code\": 50035, \"errors\": {\"avatar\": {\"_errors\": [{\"code\": \"AVATAR_RATE_LIMIT\", \"message\": \"Too fast.\"}]}}}";
    reply.refused = (Refused){.result = REFUSED, .message = {0, "Invalid Form Body", 17}, .status = 400};
    assert(read_json(&holder, (Span){refusal, sizeof refusal - 1}, &reply.refused.body));
    check("{\"avatar\": \"x\"}", "8 /x {avatar:\"x\",}");
    assert(last.status == 400 && !strcmp(last_message, "Too fast.") && !last.len);
    char words[400];
    memset(words, 'a', sizeof words);
    reply.refused.body = (Value){{0}}, reply.refused.message = (String){0, words, sizeof words};
    check("{}", "8 /x {}");
    assert(last.status == 400 && strlen(last_message) == 255);
    reply.refused.status = 7;
    check("{}", "8 /x {}");
    assert(!last.status && !*last_message);
    reply.words[0] = 5;
    check("{}", "8 /x {}");
    assert(!last.status && !*last_message);
    does_nothing = 1;
    int before = answers;
    assert(rustcord_request(&client, GET, "/x", NULL, answered, &answers));
    work();
    assert(answers == before + 1 && !last.status);
    does_nothing = 0;
    while (holder.part_count) free(holder.parts[--holder.part_count]);
    *(size_t *)client_bytes = 1; // The last user of a client does not free it.
    release(client_bytes);
    assert(*(size_t *)client_bytes == 1);
    stop(NULL);
    before = wakes;
    assert(rustcord_request(&client, GET, "/x", NULL, answered, &answers) && wakes == before);

    // Messages wait for the mouse or the keyboard.
    last_input = seconds() - 100;
    finish_update(&client);
    assert(updates == 1 && checks == 1);
    rustcord_show(0, "Heart", "First"), rustcord_show(1, "Heart", "Second");
    finish_update(&client);
    assert(!shown && rustcord_is_showing());
    Pair kept = receive_input(&client, "event");
    assert(kept.words[0] == 5 && kept.words[1] == 6);
    finish_update(&client);
    assert(shown == 2 && !rustcord_is_showing() && !strcmp(shown_text, "Second") && last_shown.kind == 2 && last_shown.icon == 0xffff);
    rustcord_show(0, "Heart", "Third\xc3");
    finish_update(&client);
    assert(shown == 3 && !strcmp(shown_text, "Third") && last_shown.kind == 0 && last_shown.icon == 7 && updates == 4);

    // Rust texts have to be UTF-8.
    const char *const texts[] = {"", "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80z", "a\xc3", "a\xe2\x82", "a\xc0\xaf", "a\xe0\x80\x80", "a\xed\xa0\xbd", "a\xf0\x80\x80\x80", "a\xf4\x90\x80\x80", "a\xff", "a\x80"};
    for (size_t i = 0; i < sizeof texts / sizeof *texts; i++) assert(text_len(texts[i]) == (i < 2 ? strlen(texts[i]) : 1));
    puts("TEST_CLIENT_OK");
}
