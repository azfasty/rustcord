#include "../plugins/settings.c"
#include <assert.h>
#include <unistd.h>

void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; }
static int redrawn;
static void fake_redraw(void *app, uint32_t index, uint32_t version) { assert(!app && index == 4 && version == 5); redrawn++; }
static void *fake_title(void *out, int page) { (void)page; return out; }
static int fake_visible(int page, size_t flags) { (void)flags; return 0xffffff00 | (page == 2); }

int main(void) {
    char dir[] = "/tmp/rustcord-test-XXXXXX", path[64];
    assert(mkdtemp(dir));
    setenv("XDG_CONFIG_HOME", dir, 1);
    snprintf(path, sizeof path, "%s/rustcord.conf", dir);
    functions[REDRAW].original = fake_redraw;
    functions[TITLE].original = fake_title;
    functions[IS_VISIBLE].original = fake_visible;

    // A switch turns its plugin off, then on, and the choice is kept.
    for (int n = 0; n < PLUGINS; n++) rustcord_enabled[n] = 1;
    view_id[0] = 4, view_id[1] = 5;
    size_t plugin = SILENT_TYPING;
    on_switch(&plugin, 0, NULL, NULL);
    assert(redrawn == 1 && !rustcord_enabled[SILENT_TYPING] && rustcord_enabled[MESSAGE_LOGGER]);
    rustcord_enabled[SILENT_TYPING] = 1;
    load();
    assert(!rustcord_enabled[SILENT_TYPING] && rustcord_enabled[MESSAGE_LOGGER]);
    on_switch(&plugin, 1, NULL, NULL);
    load();
    assert(rustcord_enabled[SILENT_TYPING]);

    // Only the staff page changes.
    Text name = {0, NULL, 0};
    title(&name, 2);
    assert(!name.at && is_visible(2, 0) && !is_visible(3, 0) && is_visible(PAGE, 0));
    title(&name, PAGE);
    assert(!strcmp(name.at, "Plugins") && name.len == 7);

    unlink(path);
    rmdir(dir);
    puts("TEST_SETTINGS_OK");
}
