#include "../plugins/no-f1.c"
#include <assert.h>
#include <string.h>

int rustcord_enabled[PLUGINS] = {[NO_F1] = 1};
static int hooked, opened, key, key_functions, app;
void rustcord_hook(const char *plugin, Function *list, int count) { assert(!strcmp(plugin, "NoF1") && list == functions && count == 2); hooked++; }
static void original(Action *action, void *k, const void *f, void *a) { assert(*action->is_left && k == &key && f == &key_functions && a == &app); opened++; }

int main(void) {
    rustcord_start_no_f1();
    assert(hooked == 1 && functions[0].hook == (void *)open_help && functions[1].hook == (void *)open_help && !strcmp(functions[0].code, functions[1].code));
    functions[0].original = original;
    uint64_t is_left = 1;
    unsigned char is_done[2] = {0};
    Action action = {&is_left, NULL, is_done};
    open_help(&action, &key, &key_functions, &app);
    assert(!opened && !is_left && is_done[0] == 1 && !is_done[1]);
    rustcord_enabled[NO_F1] = 0, is_left = 1, is_done[0] = 0;
    open_help(&action, &key, &key_functions, &app);
    assert(opened == 1 && is_left && !is_done[0]);
}
