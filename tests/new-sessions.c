#include <time.h>
static time_t present = 1000000;
#define time(out) (present)
#include "../plugins/new-sessions.c"
#include <assert.h>

int rustcord_enabled[PLUGINS] = {[NEW_SESSIONS] = 1};
static int absent, missing, waiting;
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; missing++; }
static char folder[] = "/tmp/rustcord-test-XXXXXX";
void rustcord_path(char out[4096], const char *name) { snprintf(out, 4096, "%s/%s", folder, name); }
static char told[4096];
void rustcord_show(int is_error, const char *icon, const char *text) { assert(!is_error && *icon); snprintf(told + strlen(told), sizeof told - strlen(told), "%s|", text); waiting = 1; }
int rustcord_is_showing(void) { return waiting; }

static Client connected[2] = {{told, 1}, {folder, 2}};
static int connected_count = 1, asked, status = 200;
static const char *devices = "[]";
int rustcord_clients(void *app, Client clients[16]) { assert(app == told); memcpy(clients, connected, sizeof connected); return connected_count; }
static AnswerHandler handler;
static void *handler_data;
int rustcord_request(const Client *client, int method, const char *path, const char *json, AnswerHandler answer, void *data) {
    assert(method == GET && !strcmp(path, "/auth/sessions") && !json && (client->user == 1 || client->user == 2));
    asked++, handler = answer, handler_data = data;
    return 1;
}
static void answer(void) {
    char *json;
    int len = asprintf(&json, "{\"user_sessions\": %s}", devices);
    char *exact = malloc(len); // Not terminated: reading past the end is an error.
    memcpy(exact, json, len);
    handler(&(Answer){status, exact, len, "", NULL}, handler_data);
    free(exact), free(json);
}
static void look(const char *list, int expected) { // At all the accounts that are due.
    int before = asked;
    present++, devices = list;
    rustcord_check_sessions(told);
    if (asked - before != expected) fprintf(stderr, "asked %d times instead of %d\n", asked - before, expected), abort();
    if (expected) answer();
}
static void expect(const char *expected) {
    if (strcmp(told, expected)) fprintf(stderr, "expected %s\n     got %s\n", expected, told), abort();
    *told = 0;
}
static void file_is(const char *user, const char *expected) {
    char path[4096], text[4096] = {0};
    snprintf(path, sizeof path, "%s/sessions-%s.txt", folder, user);
    FILE *file = fopen(path, "r");
    if (file) assert(fread(text, 1, sizeof text - 1, file) < sizeof text - 1), fclose(file);
    if (file ? strcmp(text, expected ? expected : "") || !expected : !!expected) fprintf(stderr, "expected %s\n     got %s\n", expected, text), abort();
}
static void connect_with(const char *json) {
    size_t len = strlen(json);
    char *exact = malloc(len + !len);
    memcpy(exact, json, len);
    rustcord_know_session(exact, len);
    free(exact);
}
static int handled;
static void *handle(void *out, void *state, Event *event, void *extra) { (void)state, (void)event, (void)extra; handled++; return out; }
EventHandler rustcord_on(const char *event, EventHandler replacement) { assert(!strcmp(event, "SESSIONS_REPLACE") && replacement == devices_changed); return absent ? NULL : handle; }
static void change(uint64_t user) {
    uint64_t state[7] = {[6] = user};
    int before = handled;
    assert(devices_changed(told, state, NULL, NULL) == told && handled == before + 1);
}
#define DEVICE(code, system, program, place) "{\"id_hash\": \"" code "\", \"client_info\": {\"os\": " system ", \"platform\": " program ", \"location\": " place "}}"
#define OWN DEVICE("own=", "\"Linux\"", "\"Discord Client\"", "\"Lyon, Rhone, France\"")
#define PHONE DEVICE("phone=", "\"iOS\"", "\"Discord iOS\"", "\"Lyon, Auvergne-Rhone-Alpes, France\"")
#define CHROME DEVICE("chrome=", "\"Windows\"", "\"Chrome\"", "\"Paris, France\"")
#define ODD DEVICE("odd=", "null", "null", "null")

int main(void) {
    assert(mkdtemp(folder));
    absent = 1;
    rustcord_start_new_sessions();
    assert(missing == 1);
    absent = 0;
    rustcord_start_new_sessions();
    assert(missing == 1);

    // Nothing before the account is known, or with an account that is not one.
    look("", 0);
    const char *const bad[] = {"", "{", "[]", "{}", "{\"user\":{\"id\":\"1\"}}", "{\"user\":{\"id\":1},\"auth_session_id_hash\":\"own=\"}", "{\"user\":{},\"auth_session_id_hash\":\"own=\"}", "{\"user\":{\"id\":\"1\"},\"auth_session_id_hash\":\"\"}"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) connect_with(bad[i]), look("", 0);

    // The first time, everything is known.
    connect_with("{\"user\":{\"id\":\"1\",\"username\":\"tester\",\"global_name\":null},\"auth_session_id_hash\":\"own=\"}");
    look("[" OWN "," PHONE "]", 1);
    expect("");
    file_is("1", NULL);
    look("", 0);
    file_is("1", "own=\nphone=\n");

    // Only once every fifteen minutes, or a minute after the last time if Discord tells that something changed.
    present += RARELY - 10;
    look("", 0);
    present += 10;
    look("[" OWN "," PHONE "]", 1);
    change(1), change(1), change(2);
    look("", 0);
    present += OFTEN;
    look("[" OWN "," PHONE "," CHROME "]", 1);
    expect("New login: Chrome on Windows, Paris, France|");
    present += OFTEN;
    look("", 0);

    // It is only known once the message was shown.
    file_is("1", "own=\nphone=\n");
    waiting = 0;
    look("", 0);
    file_is("1", "own=\nphone=\nchrome=\n");

    // Not twice, and not for devices that left. One that comes back is new.
    change(1);
    look("[" OWN "," CHROME "]", 1);
    expect("");
    look("", 0);
    file_is("1", "own=\nchrome=\n");
    change(1), present += OFTEN;
    look("[" PHONE "," ODD "," CHROME "]", 1);
    expect("New login: Discord iOS on iOS, Lyon, France|New login: unknown device|");
    waiting = 0;

    // Bad answers change nothing.
    const char *const worse[] = {"[]", "[{}]", "null", "[{\"id_hash\": null}]", "[{\"id_hash\": \"\"}]", "[{\"id_hash\": \"x\"", ""};
    look("", 0);
    for (size_t i = 0; i < sizeof worse / sizeof *worse; i++) {
        present += RARELY;
        look(worse[i], 1), expect("");
        look("", 0);
    }
    status = 401, present += RARELY;
    look("[" DEVICE("x", "\"a\"", "\"b\"", "\"c\"") "]", 1);
    status = 0, present += RARELY;
    look("", 1);
    status = 200;
    expect("");

    // With another account, the message says which one. This device has a new code after it logs in again.
    connect_with("{\"user\":{\"id\":\"1\",\"username\":\"tester\",\"global_name\":\"Tester\"},\"auth_session_id_hash\":\"new=\"}");
    look("[" DEVICE("new=", "\"Linux\"", "\"Discord Client\"", "\"Lyon\"") "," CHROME "," PHONE "," ODD "]", 1);
    expect("");
    connect_with("{\"user\":{\"id\":\"2\",\"username\":\"second\",\"global_name\":\"\"},\"auth_session_id_hash\":\"own=\"}");
    look("", 0); // Not connected yet.
    connected_count = 2;
    look("[" OWN "]", 1);
    look("", 0);
    file_is("2", "own=\n");
    change(2), present += OFTEN;
    look("[" OWN "," DEVICE("own", "\"\"", "\"Safari\"", "\"Nowhere\"") "]", 1);
    expect("New login to second: Safari, Nowhere|");
    waiting = 0;

    // Turned off, it forgets everything. On again, it is like the first time.
    rustcord_enabled[NEW_SESSIONS] = 0;
    present += RARELY;
    look("", 0);
    file_is("1", NULL), file_is("2", NULL);
    connected_count = 1, rustcord_enabled[NEW_SESSIONS] = 1;
    look("[" OWN "," PHONE "," CHROME "]", 1);
    expect("");

    // The file of before is used at the next start.
    look("", 0);
    file_is("1", "new=\nown=\nphone=\nchrome=\n");
    memset(accounts, 0, sizeof accounts);
    connect_with("{\"user\":{\"id\":\"1\",\"username\":\"tester\"},\"auth_session_id_hash\":\"own=\"}");
    look("[" OWN "," ODD "," CHROME "]", 1);
    expect("New login: unknown device|");

    char command[100];
    snprintf(command, sizeof command, "rm -r %s", folder);
    assert(!system(command));
    puts("TEST_NEW_SESSIONS_OK");
}
