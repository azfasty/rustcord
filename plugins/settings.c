// The Plugins page in the settings, in place of one that only Discord's staff can see.
// Choices are saved in ~/.config/rustcord.conf.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rustcord.h"

static const struct { const char *id, *name, *description; } plugins[PLUGINS] = {
    [MESSAGE_LOGGER] = {"rustcord-message-logger", "MessageLogger", "Keeps deleted messages, in red, and the old versions of edited ones, in gray."},
    [SILENT_TYPING] = {"rustcord-silent-typing", "SilentTyping", "Nobody sees that you are typing."},
    [NO_REPLY_MENTION] = {"rustcord-no-reply-mention", "NoReplyMention", "Replies do not ping the person, unless you turn the ping on for that reply."},
    [CLEAR_URLS] = {"rustcord-clear-urls", "ClearURLs", "Removes trackers from the links you send."},
    [ANONYMISE_FILE_NAMES] = {"rustcord-anonymise-file-names", "AnonymiseFileNames", "Replaces the names of the files you send with random letters. Discord itself still sees the real name."},
    [UNINDENT] = {"rustcord-unindent", "Unindent", "Removes the extra indentation of the code blocks you send."},
};
int rustcord_enabled[PLUGINS] = {[MESSAGE_LOGGER] = 1, [SILENT_TYPING] = 1};

static void *title(void *out, int page);
static int is_visible(unsigned char page, size_t flags);
static void *draw(void *out, void *view, void *window, const uint64_t *context);

enum { TITLE, IS_VISIBLE, DRAW, NEW_SWITCH, SET_LABEL, SET_DESCRIPTION, SET_TITLE, ADD_SWITCH, TO_ELEMENT, REDRAW, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [TITLE] = {"name of a page",
        "53 48 83 ec 20 48 89 fb 40 0f b6 c6 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 ff e0 48 8d 05 ?? ?? ?? ?? 49 "
        "89 e0 49 89 00 49 c7 40 08 08 00 00 00 49 c7 40 10 01 00 00 00 49 c7 40 18 00 00 00 00 48 8d 35 ?? ?? ?? ?? "
        "48 b9 be 2e df fa a9 40 c0 48 ba 16 00 00 00 e9 ?? ?? ?? ??", title, 0, NULL},
    [IS_VISIBLE] = {"is a page in the sidebar",
        "48 b9 00 00 00 00 00 00 00 01 48 89 f0 48 c1 e8 28 83 e0 01 40 f6 c6 01", is_visible, 17, NULL},
    [DRAW] = {"draw the staff page",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 c6 48 89 cb 48 89 d5 49 89 f5 48 89 7c 24 08 4c 8d "
        "bc 24 00 01 00 00", draw, 0, NULL},
    [NEW_SWITCH] = {"new switch",
        "55 41 56 53 48 81 ec ?? ?? ?? ?? 89 cd 48 89 fb c6 44 24 10 18 48 89 74 24 18 48 89 54 24 20", NULL, 0, NULL},
    [SET_LABEL] = {"set the label of a switch",
        "41 57 41 56 41 55 41 54 53 49 89 d4 48 89 f3 49 89 fe 4c 8d ae 98 00 00 00 0f b6 86 98 00 00 00 3c ff", NULL, 0, NULL},
    [SET_DESCRIPTION] = {"set the description of a switch",
        "41 57 41 56 41 54 53 50 49 89 d7 48 89 f3 49 89 fe 4c 8d a6 b0 00 00 00 4c 89 e7 e8 b8 9b 2a fb", NULL, 0, NULL},
    [SET_TITLE] = {"set the title of a section",
        "55 41 57 41 56 41 54 53 48 83 ec 30 48 89 f3 49 89 fe 44 8a 22 41 80 fc ff 74 3f 49 89 d7 49 ff c7 48 8d 7c "
        "24 18 44 88 27 41 0f 10 07 0f 11 47 01 49 8b 47 0f 48 89 47 10 ff 15 69", NULL, 0, NULL},
    [ADD_SWITCH] = {"add a switch to a section",
        "41 56 53 48 83 ec 48 48 89 f3 49 89 fe 48 8d 05 9a 8a af 0f", NULL, 0, NULL},
    [TO_ELEMENT] = {"section to element",
        "53 48 81 ec f0 03 00 00 48 89 fb 48 8d bc 24 30 03 00 00 ba 90 00 00 00 ff 15 02 85", NULL, 0, NULL},
    [REDRAW] = {"redraw a view",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 89 d1 89 f2 49 89 fe 89 34 24 89 4c 24 04", NULL, 0, NULL},
};
#define PAGE 0x19

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
typedef struct { size_t strong, weak, plugin; } Click; // An Rc<dyn Fn>.
typedef struct { uint64_t element[0x1f0 / 8], texts[0x58 / 8]; const void *click, *click_functions; uint64_t checked; } Switch;
typedef struct { size_t capacity; const void *children; size_t len; unsigned char texts[3][24]; const void *location; uint64_t unknown[4], style; } Section;
_Static_assert(sizeof(Switch) == 0x260 && sizeof(Section) == 0x90, "Phoenix's sizes");

static uint32_t view_id[2];

static FILE *open_config(const char *mode) {
    char path[4096];
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (config && *config) snprintf(path, sizeof path, "%s/rustcord.conf", config);
    else snprintf(path, sizeof path, "%s/.config/rustcord.conf", home ? home : "");
    return fopen(path, mode);
}

static void load(void) {
    char line[64];
    FILE *file = open_config("r");
    if (!file) return;
    while (fgets(line, sizeof line, file)) {
        char *value = strchr(line, '=');
        if (!value) continue;
        *value++ = 0;
        for (int n = 0; n < PLUGINS; n++) if (!strcmp(line, plugins[n].name)) rustcord_enabled[n] = *value == '1';
    }
    fclose(file);
}

static void save(void) {
    FILE *file = open_config("w");
    if (!file) { perror("RustCord: settings not saved"); return; }
    for (int n = 0; n < PLUGINS; n++) fprintf(file, "%s=%d\n", plugins[n].name, rustcord_enabled[n]);
    if (fclose(file)) perror("RustCord: settings not saved");
}

static void on_switch(const size_t *plugin, int checked, void *window, void *app) {
    (void)checked, (void)window;
    rustcord_enabled[*plugin] = !rustcord_enabled[*plugin];
    save();
    ((void (*)(void *, uint32_t, uint32_t))functions[REDRAW].original)(app, view_id[0], view_id[1]);
}

static void *title(void *out, int page) {
    if ((unsigned char)page != PAGE) return ((void *(*)(void *, int))functions[TITLE].original)(out, page);
    *(Text *)out = (Text){0x18, "Plugins", 7};
    return out;
}

static int is_visible(unsigned char page, size_t flags) {
    return page == PAGE || (((int (*)(int, size_t))functions[IS_VISIBLE].original)(page, flags) & 1);
}

static Text text(const char *string) { return (Text){0x18, string, strlen(string)}; }

// Labels and descriptions belong to the element, which Phoenix moves.
static void set_text(Switch *full, int function, const char *string) {
    uint64_t element[0x1f0 / 8];
    Text value = text(string);
    ((void (*)(void *, void *, Text *))functions[function].original)(element, full->element, &value);
    memcpy(full->element, element, sizeof element);
}

static void *draw(void *out, void *view, void *window, const uint64_t *context) {
    static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1};
    static const struct { void *drop; size_t size, align; void (*call[3])(const size_t *, int, void *, void *); } click_functions = {NULL, 8, 8, {on_switch, on_switch, on_switch}};
    static Click clicks[PLUGINS];
    (void)view, (void)window;
    memcpy(view_id, context + 1, sizeof view_id);
    Section untitled = {0, (void *)8, 0, {{0xff}, {0xff}, {0xff}}, &location, {0}, 3}, section, next;
    Text label = text("Plugins");
    ((void (*)(void *, void *, Text *))functions[SET_TITLE].original)(&section, &untitled, &label);
    for (size_t n = 0; n < PLUGINS; n++) {
        Switch full;
        ((void (*)(void *, const char *, size_t, int))functions[NEW_SWITCH].original)(&full, plugins[n].id, strlen(plugins[n].id), rustcord_enabled[n]);
        set_text(&full, SET_LABEL, plugins[n].name);
        set_text(&full, SET_DESCRIPTION, plugins[n].description);
        clicks[n] = (Click){1 << 30, 1 << 30, n}; // Never freed by Phoenix.
        full.click = &clicks[n];
        full.click_functions = &click_functions;
        ((void (*)(void *, void *, void *))functions[ADD_SWITCH].original)(&next, &section, &full);
        section = next;
    }
    ((void (*)(void *, void *))functions[TO_ELEMENT].original)(out, &section);
    return out;
}

void rustcord_start_settings(void) {
    load();
    rustcord_hook("Plugins page", functions, FUNCTIONS);
}
