#include "../plugins/call-timer.c"
#include <assert.h>
#include <string.h>

int rustcord_enabled[PLUGINS] = {[CALL_TIMER] = 1};
static int not_found, absent, no_event, missing, replaced;
int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin; assert(list == functions && count == FUNCTIONS); return not_found; }
void rustcord_missing(const char *plugin, const char *name) { (void)name; assert(!strcmp(plugin, "CallTimer")); missing++; }
void rustcord_replace(Function *list, int count) { assert(list == &text ? count == 1 : list == functions && count == FUNCTIONS); replaced++; }

static uint64_t state[7];
static int window, app, freed, handled, counted, drawn;
static int64_t given;
static Pair next = {{1, 0}};
static const char *status_name = "Voice Connected";
static void *fake_state(void *w, void *a) { assert(w == &window && a == &app); return state; }
static void fake_drop(String *string) { if (string->capacity) free(string->at), freed++; }
static void fake_count(void) {}
Pair rustcord_pair(void *function, const uint64_t with[6]) {
    const ElementId *id = (const ElementId *)with[1];
    assert(function == (void *)fake_count && with[0] == (uint64_t)state && id->kind == NAME && id->text_kind == STATIC && id->len == strlen(id->text));
    assert(!with[3] && with[4] == (uint64_t)&window && with[5] == (uint64_t)&app);
    given = with[2], counted++;
    return next;
}
static void *fake_text(String *out, unsigned char status, const void *language) {
    (void)status;
    assert(language == state);
    *out = (String){strlen(status_name), strdup(status_name), strlen(status_name)};
    return out;
}
static size_t longer;
void *rustcord_called(const Function *function, size_t offset) {
    void *all[] = {fake_state, fake_text, fake_drop, fake_count};
    int i = function == &functions[PANEL] ? 0 : function == &functions[BANNER] ? 3 : offset == 0x50 + longer ? 1 : 2;
    assert(i % 3 == 0 || offset == 0x50 + longer || offset == 0x84 + longer);
    return i == absent - 1 ? NULL : all[i];
}
static void *original(void *out, void *s, Event *event, void *extra) { assert(s == state && event->json_len && extra == &app); handled++; return out; }
EventHandler rustcord_on(const char *event, EventHandler handler) { assert(!strcmp(event, "VOICE_STATE_UPDATE") && handler == on_voice); return no_event ? NULL : original; }

static char shown[300];
static void show(int status) {
    String out;
    assert(status_text(&out, status, state) == &out);
    snprintf(shown, sizeof shown, "%.*s", (int)out.len, out.at);
    fake_drop(&out);
}
static int status = VOICE_CONNECTED;
static void *fake_panel(void *out, void *s, unsigned char a, unsigned char b, void *w, void *ap) {
    assert(s == state && a == 1 && b == 0 && w == &window && ap == &app);
    show(status), drawn++;
    return out;
}
static void expect(const char *expected) {
    int out, before = drawn;
    assert(draw_panel(&out, state, 1, 0, &window, &app) == &out && drawn == before + 1);
    if (!strcmp(shown, expected)) return;
    fprintf(stderr, "expected %s\n     got %s\n", expected, shown);
    abort();
}
static void event(const char *json) {
    size_t len = strlen(json);
    char *exact = malloc(len); // Not terminated: reading past the end is an error.
    memcpy(exact, json, len);
    int before = handled, out;
    assert(on_voice(&out, state, &(Event){"VOICE_STATE_UPDATE", 18, exact, len}, &app) == &out && handled == before + 1);
    free(exact);
}

int main(void) {
    not_found = 1, rustcord_start_call_timer(), assert(!replaced && !missing);
    not_found = 0;
    unsigned char code[16] = {[9] = 0x83};
    functions[STATUS].original = code;
    for (absent = 1; absent <= 4; absent++) rustcord_start_call_timer(), assert(!replaced && missing == absent);
    absent = 0, no_event = 1, rustcord_start_call_timer(), assert(!replaced && missing == 5);
    no_event = 0, rustcord_start_call_timer(), assert(replaced == 2 && missing == 5);
    code[9] = 0x81, longer = 3, rustcord_start_call_timer(), assert(replaced == 4 && missing == 5); // Discord 2.0.102191.
    functions[PANEL].original = fake_panel;

    // Before Discord connects, and when others join.
    event("{\"user_id\":\"5\",\"channel_id\":\"10\"}"), assert(!start);
    state[6] = 7;
    event("{\"user_id\":\"5\",\"channel_id\":\"10\"}"), assert(!start);
    expect("Voice Connected"), assert(!counted);

    int64_t before = time(NULL) * 1000ll;
    event("{\"guild_id\":\"1\",\"user_id\":\"7\",\"channel_id\":\"10\",\"self_mute\":false}");
    assert(start >= before && start <= time(NULL) * 1000ll + 1000);
    expect("Voice Connected 0:00"), assert(counted == 1 && given == start);
    next.words[1] = 9, expect("Voice Connected 0:09");
    next.words[1] = 754, expect("Voice Connected 12:34");
    next.words[1] = 3599, expect("Voice Connected 59:59");
    next.words[1] = 3600, expect("Voice Connected 1:00:00");
    next.words[1] = 360000 + 61, expect("Voice Connected 100:01:01");
    next.words[0] = 0, expect("Voice Connected 0:00"), next = (Pair){{1, 5}};
    status = VIDEO_CONNECTED, status_name = "Vidéo connectée", expect("Vidéo connectée 0:05");
    status = 3, status_name = "Connecting", expect("Connecting");
    status = VOICE_CONNECTED;
    char name[300];
    memset(name, 'a', sizeof name - 1), name[sizeof name - 1] = 0, status_name = name, expect(name); // Too long.
    status_name = "Voice Connected";
    show(VOICE_CONNECTED), assert(!strcmp(shown, "Voice Connected")); // Elsewhere than in the panel.

    // The time goes on in the same channel, and starts again in another one or with another account.
    start = 1; event("{\"user_id\":\"7\",\"channel_id\":\"10\",\"self_mute\":true}"), assert(start == 1);
    event("{\"user_id\":\"5\",\"channel_id\":null}"), assert(start == 1);
    event("{\"user_id\":\"7\",\"channel_id\":\"11\"}"), assert(start >= before);
    start = 1; event("{\"guild_id\":null,\"user_id\":\"7\",\"channel_id\":\"12\"}"), assert(start >= before);
    start = 1; state[6] = 8; event("{\"user_id\":\"8\",\"channel_id\":\"12\"}"), assert(start >= before);
    // Another account is connected at the same time.
    start = 1; state[6] = 9;
    event("{\"user_id\":\"9\",\"channel_id\":null}"), event("{\"user_id\":\"8\",\"channel_id\":null}"), assert(start == 1);
    state[6] = 8, event("{\"user_id\":\"8\",\"channel_id\":\"12\"}"), assert(start == 1);
    state[6] = 9, event("{\"user_id\":\"9\",\"channel_id\":\"12\"}"), assert(start >= before); // It takes the call.
    start = 1; state[6] = 8, event("{\"user_id\":\"8\",\"channel_id\":null}"), assert(start == 1);
    event("{\"user_id\":\"8\",\"channel_id\":\"12\"}"), assert(start >= before);
    counted = 0, rustcord_enabled[CALL_TIMER] = 0, expect("Voice Connected"), assert(!counted);
    rustcord_enabled[CALL_TIMER] = 1, expect("Voice Connected 0:05");
    event("{\"user_id\":\"8\",\"channel_id\":null}"), assert(!start);
    counted = 0, expect("Voice Connected"), assert(!counted);
    assert(freed);
}
