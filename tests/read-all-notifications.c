#include "../plugins/read-all-notifications.c"
#include <assert.h>

int rustcord_enabled[PLUGINS] = {[READ_ALL_NOTIFICATIONS] = 1};
static int not_found, wrong, missing, replaced;
int rustcord_find(const char *plugin, Function *list, int count) { (void)plugin; assert(list == functions && count == FUNCTIONS); return not_found; }
void rustcord_missing(const char *plugin, const char *name) { (void)name; assert(!strcmp(plugin, "ReadAllNotifications")); missing++; }
void rustcord_replace(Function *list, int count) { assert(list == functions && count == FUNCTIONS); replaced++; }

static int window, app, built, added, helped, marked;
static char state[0x40], client[0x848], shared[0x60];
static size_t joined = 3;
uint64_t *rustcord_servers(uint64_t user, size_t *count) {
    assert(user == 7);
    uint64_t *ids = joined ? malloc(joined * sizeof *ids) : NULL;
    for (size_t i = 0; i < joined; i++) ids[i] = 100 + i;
    *count = joined;
    return ids;
}

static void fake_new(IconButton *out, const char *name, size_t len, int icon, Text *label, uint32_t is_some, uint32_t color, void *a) {
    assert(len == strlen(name) && icon == 0xa3 && label->tag == 0x18 && label->len == strlen(label->at) && is_some == 1 && color == 0xff00ff && a == &app);
    memset(out, 0, sizeof *out), built++;
}
static const void *click;
static void (*const *click_functions)(const void *, const void *, void *, void *);
static void fake_add(Node *out, void *bar, IconButton *button) {
    assert(*(uint64_t *)bar == 7 && ((Click *)button->click)->strong == 1 << 30);
    click = button->click, click_functions = button->click_functions;
    *out = (Node){{8}}, added++;
}
static uint64_t shown;
static void *fake_help(void *out, void *bar, const Help *help) { assert(help->app); shown = *(uint64_t *)bar, helped++; return out; }
static void *fake_state(void *w, void *a) { assert(w == &window && a == &app); return state; }
static void fake_handle(void) {}
Pair rustcord_pair(void *function, const uint64_t with[6]) { assert(function == (void *)fake_handle && with[0] == (uint64_t)state); return (Pair){{11, 12}}; }
static int fake_mark(void *client, uint64_t handle, uint64_t handle_functions, uint64_t folder, const uint64_t *servers, size_t count, const char *action, size_t len, void *a) {
    assert(client == state + 0x20 && handle == 11 && handle_functions == 12 && !folder && count == 3 && servers[0] == 100 && servers[2] == 102);
    assert(len == 16 && !memcmp(action, "mark-folder-read", len) && a == &app);
    return marked++;
}
int rustcord_number(const Function *function, const char *code) { assert(function == &functions[READ_STATE] && *code); return wrong == 3 ? 0 : 0x840; }
int rustcord_icon(const char *name) { assert(!strcmp(name, "DoubleCheckmark")); return wrong == 4 ? NO_ICON : 0xa3; }
void *rustcord_called(const Function *function, size_t offset) {
    assert(function == &functions[HELP]);
    return offset == 0x194 ? wrong == 1 ? NULL : fake_add : wrong == 2 ? NULL : (void *)fake_new;
}

int main(void) {
    not_found = 1, rustcord_start_read_all_notifications(), assert(!replaced && !missing);
    not_found = 0;
    functions[HELP].original = fake_help, functions[NEW_BUTTON].original = fake_new, functions[MARK_FOLDER].original = fake_mark;
    functions[WINDOW_STATE].original = fake_state, functions[HANDLE].original = fake_handle;
    for (wrong = 1; wrong <= 4; wrong++) rustcord_start_read_all_notifications(), assert(!replaced && missing == wrong);
    wrong = 0, rustcord_start_read_all_notifications(), assert(replaced == 1 && missing == 4);

    *(char **)(state + 0x20) = client, *(char **)(client + 0x840) = shared, *(uint64_t *)(shared + 0x50) = 7;

    // The button goes before Discord's own.
    Node bar = {{7}}, out;
    void *program = &app;
    unsigned char is_visible = 1;
    Help help = {&is_visible, &(Color){1, 0xff00ff}, &program};
    assert(add_help(&out, &bar, &help) == &out && built == 1 && added == 1 && helped == 1 && shown == 8);
    for (int i = 3; i < 6; i++) click_functions[i](click, NULL, &window, &app), assert(marked == i - 2);
    joined = 0, click_functions[3](click, NULL, &window, &app), assert(marked == 3);
    rustcord_enabled[READ_ALL_NOTIFICATIONS] = 0;
    assert(add_help(&out, &bar, &help) == &out && built == 1 && added == 1 && helped == 2 && shown == 7);
}
