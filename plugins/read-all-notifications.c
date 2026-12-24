// Adds a button at the top of Discord that marks all your servers as read.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rustcord.h"

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
typedef struct { size_t strong, weak; } Click; // An Rc<dyn Fn>.
typedef struct { uint64_t element[0x268 / 8]; const void *click, *click_functions; uint64_t rest[0x60 / 8]; } IconButton;
typedef struct { uint64_t words[0x88 / 8]; } Node;
typedef struct { uint32_t is_some, value; } Color;
typedef struct { const unsigned char *is_visible; const Color *color; void *const *app; } Help;
typedef struct { uint64_t at, functions; } Handle;
_Static_assert(sizeof(IconButton) == 0x2d8, "Phoenix's sizes");

static void *add_help(void *out, void *bar, const Help *help);
enum { HELP, NEW_BUTTON, MARK_FOLDER, WINDOW_STATE, HANDLE, READ_STATE, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [HELP] = {"help button",
        "41 57 41 56 41 54 53 48 81 ec ?? ?? ?? ?? 48 89 fb 48 8b 02 80 38 00 0f 84 ?? ?? ?? ?? 4c 8b 7a 08 4c 8b 72 10 48 8d 7c "
        "24 18 ba 88 00 00 00 ff 15 ?? ?? ?? ?? 48 8d 35 ?? ?? ?? ?? 48 8d bc 24 28 01 00 00 ff 15 ?? ?? ?? ?? 48 8d 15 ?? ?? ?? "
        "?? 48 8d bc 24 00 04 00 00", add_help, 0, NULL},
    [NEW_BUTTON] = {"new button with an icon",
        "41 57 41 56 53 48 81 ec ?? ?? ?? ?? 44 89 c8 48 89 fb 44 8b 9c 24 d0 05 00 00 48 83 ec 08", NULL, 0, NULL},
    [MARK_FOLDER] = {"mark a folder as read",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 d6 48 8b 94 24 d8 01 00 00 b3 02 48 83 c2 f4", NULL, 0, NULL},
    [WINDOW_STATE] = {"state of a window",
        "55 41 57 41 56 41 55 41 54 53 48 83 ec 48 48 89 f3 44 8b a7 ?? ?? 00 00 44 8b af ?? ?? 00 00 0f 10 87 ?? ?? 00 "
        "00 0f 10 8f ?? ?? 00 00 48 8d 7c 24 20", NULL, 0, NULL},
    [HANDLE] = {"handle of a state", "53 48 8b 5f 30 48 83 c7 20 ff 15 ?? ?? ?? ?? 48 89 c2 48 89 d8 5b c3", NULL, 0, NULL},
    [READ_STATE] = {"read the state of a client", // Not called: it tells where a client keeps its state.
        "41 57 41 56 41 54 53 48 83 ec ?? 49 89 ce 49 89 d7 48 89 fb 48 8b 06 48 8b b0 ?? ?? 00 00 48 83 c6 10", NULL, 0, NULL},
};
static void (*add_button)(Node *out, void *bar, IconButton *button);
static int state_place, icon;

// Does what Mark Folder As Read does, as if all the servers were in one folder.
static void read_all(const void *self, const void *event, void *window, void *app) {
    static const char action[] = "mark-folder-read";
    size_t count;
    (void)self, (void)event;
    char *shown = ((void *(*)(void *, void *))functions[WINDOW_STATE].original)(window, app), *client = *(char **)(shown + 0x20), *state = *(char **)(client + state_place) + 0x20;
    uint64_t *servers = rustcord_servers(rustcord_user(state), &count);
    if (count) {
        Handle handle = ((Handle (*)(void *))functions[HANDLE].original)(shown);
        ((int (*)(void *, Handle, uint64_t, const uint64_t *, size_t, const char *, size_t, void *))functions[MARK_FOLDER].original)(shown + 0x20, handle, 0, servers, count, action, sizeof action - 1, app);
    }
    free(servers);
}

static void *add_help(void *out, void *bar, const Help *help) {
    static const struct { void *drop; size_t size, align; void (*call[3])(const void *, const void *, void *, void *); } click_functions = {NULL, 0, 1, {read_all, read_all, read_all}};
    static Click click;
    static const char name[] = "rustcord-read-all", label[] = "Mark All Servers as Read";
    Node longer;
    if (rustcord_enabled[READ_ALL_NOTIFICATIONS]) {
        IconButton button;
        ((void (*)(IconButton *, const char *, size_t, int, Text *, uint32_t, uint32_t, void *))functions[NEW_BUTTON].original)(&button, name, sizeof name - 1, icon, &(Text){0x18, label, sizeof label - 1}, help->color->is_some, help->color->value, *help->app);
        click = (Click){1 << 30, 1 << 30}; // Never freed by Phoenix.
        button.click = &click;
        button.click_functions = &click_functions;
        add_button(&longer, bar, &button);
        bar = &longer;
    }
    return ((void *(*)(void *, void *, const Help *))functions[HELP].original)(out, bar, help);
}

void rustcord_start_read_all_notifications(void) {
    if (rustcord_find("ReadAllNotifications", functions, FUNCTIONS)) return;
    add_button = rustcord_called(&functions[HELP], 0x194);
    state_place = rustcord_number(&functions[READ_STATE], "48 8b 06 48 8b b0");
    icon = rustcord_icon("DoubleCheckmark");
    // The code above is not all of the function, so this checks that the rest did not move.
    if (!add_button || !state_place || icon == NO_ICON || rustcord_called(&functions[HELP], 0x15c) != functions[NEW_BUTTON].original) { rustcord_missing("ReadAllNotifications", "add a button"); return; }
    rustcord_replace(functions, FUNCTIONS);
}
