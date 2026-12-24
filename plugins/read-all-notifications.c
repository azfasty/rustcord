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
_Static_assert(sizeof(IconButton) == 0x2d8, "Phoenix's sizes");

static void *add_help(void *out, void *bar, const Help *help);
enum { HELP, NEW_BUTTON, MARK_FOLDER, WINDOW_STATE, HANDLE, READ_STATE, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [HELP] = {"help button",
        SYSTEM("41 57 41 56 41 54 53 48 81 ec ?? ?? ?? ?? 48 89 fb 48 8b 02 80 38 00 0f 84 ?? ?? ?? ?? 4c 8b 7a 08 4c 8b 72 10 48 8d 7c "
        "24 18 ba 88 00 00 00 ff 15 ?? ?? ?? ?? 48 8d 35 ?? ?? ?? ?? 48 8d bc 24 28 01 00 00 ff 15 ?? ?? ?? ?? 48 8d 15 ?? ?? ?? "
        "?? 48 8d bc 24 00 04 00 00",
        "55 41 57 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 80 00 00 00 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 89 ce 49 8b "
        "00 80 38 00 0f 84 ?? ?? ?? ?? 49 8b 58 08 4d 8b 70 10 48 8d 8d ?? ?? ?? ?? 41 b8 88 00 00 00 e8 ?? ?? ?? ?? c6 85 ?? "
        "?? ?? ?? 01 48 8d 15 ?? ?? ?? ?? 48 8d 8d ?? ?? ?? ?? e8 ?? ?? ?? ?? 90 c6 85 ?? ?? ?? ?? 01 4c 8d 05 ?? ?? ?? ?? 48 "
        "8d 4d c0 48 8d 95 ?? ?? ?? ?? 41 b9 09 00 00 00"), add_help, 0, NULL},
    [NEW_BUTTON] = {"new button with an icon",
        SYSTEM("41 57 41 56 53 48 81 ec ?? ?? ?? ?? 44 89 c8 48 89 fb 44 8b 9c 24 d0 05 00 00 48 83 ec 08",
        "56 57 53 48 81 ec ?? ?? ?? ?? 48 89 ce 48 8b 84 24 ?? ?? ?? ?? 8b 8c 24 ?? ?? ?? ?? 44 8b 94 24 ?? ?? ?? ?? 4c 8b 9c "
        "24 ?? ?? ?? ?? 4c 89 5c 24 70 45 31 db 44 88 5c 24 58"), NULL, 0, NULL},
    [MARK_FOLDER] = {"mark a folder as read",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 d6 48 8b 94 24 d8 01 00 00 b3 02 48 83 c2 f4",
        "56 57 48 83 ec ?? 40 b6 02 4c 8b 9c 24 ?? ?? ?? ?? 49 83 c3 f4 49 83 fb 04"), NULL, 0, NULL},
    [WINDOW_STATE] = {"state of a window", WINDOW_STATE_CODE, NULL, 0, NULL},
    [HANDLE] = {"handle of a state", SYSTEM("53 48 8b 5f 30 48 83 c7 20 ff 15 ?? ?? ?? ?? 48 89 c2 48 89 d8 5b c3",
        "56 48 83 ec 20 48 8b 71 30 48 83 c1 20 e8 ?? ?? ?? ?? 48 89 c2 48 89 f0 48 83 c4 20 5e c3"), NULL, 0, NULL},
    [READ_STATE] = {"read the state of a client", READ_STATE_CODE, NULL, 0, NULL},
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
        Pair handle = rustcord_pair(functions[HANDLE].original, (uint64_t[6]){(uint64_t)shown});
        ((int (*)(void *, uint64_t, uint64_t, uint64_t, const uint64_t *, size_t, const char *, size_t, void *))functions[MARK_FOLDER].original)(shown + 0x20, handle.words[0], handle.words[1], 0, servers, count, action, sizeof action - 1, app);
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
    add_button = rustcord_called(&functions[HELP], SYSTEM(0x194, 0x1ea));
    state_place = rustcord_number(&functions[READ_STATE], STATE_PLACE);
    icon = rustcord_icon("DoubleCheckmark");
    // The code above is not all of the function, so this checks that the rest did not move.
    if (!add_button || !state_place || icon == NO_ICON || rustcord_called(&functions[HELP], SYSTEM(0x15c, 0x1b3)) != functions[NEW_BUTTON].original) { rustcord_missing("ReadAllNotifications", "add a button"); return; }
    rustcord_replace(functions, FUNCTIONS);
}
