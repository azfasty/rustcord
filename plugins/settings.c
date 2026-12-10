// The "Plugins" page in Phoenix's settings. It takes the place of a page that only Discord's staff can
// see. Which plugins are on is kept in ~/.config/rustcord.conf.
#define _GNU_SOURCE
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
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
    [TITLE] = FUNCTION( // name of a page
        "\x53\x48\x83\xec\x20\x48\x89\xfb\x40\x0f\xb6\xc6\x48\x8d\x0d\xdf\xe1\xaa\xf3\x48\x63\x04\x81\x48", title, NULL),
    [IS_VISIBLE] = FUNCTION( // whether a page is in the sidebar
        "\x48\xb9\x00\x00\x00\x00\x00\x01\x00\x00\x40\xf6\xc6\x01\x74\x20\xb0\x01\x40\x80\xff\x18\x74\x17", is_visible, NULL),
    [DRAW] = FUNCTION( // staff page
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x28\x08\x00\x00\x48\x89\xcd\x49\x89\xd5\x49", draw, NULL),
    [NEW_SWITCH] = FUNCTION( // new switch
        "\x55\x53\x48\x81\xec\xf8\x03\x00\x00\x89\xcd\x48\x89\xfb\xc6\x44\x24\x08\x18\x48\x89\x74\x24\x10", NULL, NULL),
    [SET_LABEL] = FUNCTION( // switch label
        "\x41\x56\x53\x48\x81\xec\xd8\x03\x00\x00\x48\x89\xf3\x49\x89\xfe\x48\x8d\x84\x24\xf0\x01\x00\x00"
        "\xb9\xe8\x01\x00\x00\x48\x89\xc7\xf3\xa4\x48\x8d\x7c\x24\x08\x48\x89\xc6\xff\x15\x74\x46\xc1\x0d", NULL, NULL),
    [SET_DESCRIPTION] = FUNCTION( // switch description
        "\x41\x56\x53\x48\x81\xec\xd8\x03\x00\x00\x48\x89\xf3\x49\x89\xfe\x48\x8d\x84\x24\xf0\x01\x00\x00"
        "\xb9\xe8\x01\x00\x00\x48\x89\xc7\xf3\xa4\x48\x8d\x7c\x24\x08\x48\x89\xc6\xff\x15\x60\x3f\xc1\x0d", NULL, NULL),
    [SET_TITLE] = FUNCTION( // section title
        "\x55\x41\x57\x41\x56\x53\x48\x83\xec\x38\x48\x89\xf3\x49\x89\xfe\x40\x8a\x2a\x40\x80\xfd\xff\x74"
        "\x3c\x49\x89\xd7\x49\xff\xc7\x48\x8d\x7c\x24\x20\x40\x88\x2f\x41\x0f\x10\x07\x0f\x11\x47\x01\x49"
        "\x8b\x47\x0f\x48\x89\x47\x10\xff\x15\x13\xc6\xc4\x0d\x48\x85\xd2", NULL, NULL),
    [ADD_SWITCH] = FUNCTION( // add a switch to a section
        "\x41\x56\x53\x48\x83\xec\x48\x48\x89\xf3\x49\x89\xfe\x48\x8d\x05\x6c\x0c\x1c\x0d\x48\x89\xe7\x48", NULL, NULL),
    [TO_ELEMENT] = FUNCTION( // section to element
        "\x53\x48\x81\xec\xd0\x03\x00\x00\x48\x89\xfb\x0f\x10\x46\x60\x0f\x11\x84\x24\x98\x03\x00\x00\x0f"
        "\x10\x46\x50\x0f\x11\x84\x24\x88\x03\x00\x00\x0f\x10\x46\x40\x0f\x11\x84\x24\x78\x03\x00\x00\x0f"
        "\x10\x06\x0f\x10\x4e\x10\x0f\x10\x56\x20\x0f\x10\x5e\x30\x0f\x11\x9c\x24\x68\x03\x00\x00\x0f\x11"
        "\x94\x24\x58\x03\x00\x00\x0f\x11\x8c\x24\x48\x03\x00\x00\x0f\x11\x84\x24\x38\x03\x00\x00\xc7\x84"
        "\x24\xb8\x03\x00\x00\x00\x00\x00\x00\x48\xc7\x44\x24\x18\x02\x00\x00\x00\x48\xc7\x84\x24\xc0\x03"
        "\x00\x00\x00\x00\x00\x00\x48\xc7\x44\x24\x08\x00\x00\x00\x00\xc6\x84\x24\xc8\x03\x00\x00\x00\x48"
        "\xc7\x84\x24\x98\x02\x00\x00\x02\x00\x00\x00\x48\x8d\x05\x2e\x72", NULL, NULL),
    [REDRAW] = FUNCTION( // redraw a view
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\xc8\x00\x00\x00\x89\xd1\x89\xf2\x49\x89\xfe", NULL, NULL),
};
#define PAGE 0x18

// Rust values, as Phoenix lays them out.
typedef struct { uint64_t tag; const char *at; size_t len; } Text; // A static SharedString.
typedef struct { size_t strong, weak, plugin; } Click; // An Rc<dyn Fn>.
typedef struct { uint64_t id[0x240 / 8]; const void *click, *click_functions; char rest[8]; } Switch;
typedef struct { size_t capacity; const void *children; size_t len; unsigned char texts[3][24]; const void *location; uint64_t style; } Section;
_Static_assert(sizeof(Switch) == 0x258 && sizeof(Section) == 0x70, "Phoenix's sizes");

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

static void *draw(void *out, void *view, void *window, const uint64_t *context) {
    static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1};
    static const struct { void *drop; size_t size, align; void (*call[3])(const size_t *, int, void *, void *); } click_functions = {NULL, 8, 8, {on_switch, on_switch, on_switch}};
    static Click clicks[PLUGINS];
    (void)view, (void)window;
    memcpy(view_id, context + 1, sizeof view_id);
    Section untitled = {0, (void *)8, 0, {{0xff}, {0xff}, {0xff}}, &location, 3}, section, next;
    Text label = text("Plugins");
    ((void (*)(void *, void *, Text *))functions[SET_TITLE].original)(&section, &untitled, &label);
    for (size_t n = 0; n < PLUGINS; n++) {
        Switch plain, labelled, full;
        ((void (*)(void *, const char *, size_t, int))functions[NEW_SWITCH].original)(&plain, plugins[n].id, strlen(plugins[n].id), rustcord_enabled[n]);
        label = text(plugins[n].name);
        ((void (*)(void *, void *, Text *))functions[SET_LABEL].original)(&labelled, &plain, &label);
        label = text(plugins[n].description);
        ((void (*)(void *, void *, Text *))functions[SET_DESCRIPTION].original)(&full, &labelled, &label);
        clicks[n] = (Click){1 << 30, 1 << 30, n}; // Never freed by Phoenix.
        full.click = &clicks[n];
        full.click_functions = &click_functions;
        ((void (*)(void *, void *, void *))functions[ADD_SWITCH].original)(&next, &section, &full);
        section = next;
    }
    ((void (*)(void *, void *))functions[TO_ELEMENT].original)(out, &section);
    return out;
}

typedef struct { Function *functions; int count; } Request;

static int find(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Request *request = data;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X)) continue;
        for (Function *f = request->functions; f < request->functions + request->count; f++)
            if (!f->original) f->original = memmem((void *)(info->dlpi_addr + ph->p_vaddr), ph->p_filesz, f->bytes, f->len);
    }
    return 1; // The first object is the main program.
}

// Each function is called through pointers, so replacing them is enough.
static int replace(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Request *request = data;
    uintptr_t page = sysconf(_SC_PAGESIZE);
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        void **p = (void **)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        void **end = (void **)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 1 <= end; p++)
            for (Function *f = request->functions; f < request->functions + request->count; f++)
                if (f->hook && *p == f->original && !mprotect((void *)((uintptr_t)p & -page), page, PROT_READ | PROT_WRITE)) *p = f->hook;
    }
    return 1;
}

int rustcord_hook(Function *list, int count) {
    Request request = {list, count};
    dl_iterate_phdr(find, &request);
    for (int n = 0; n < count; n++) if (!list[n].original) return 0;
    dl_iterate_phdr(replace, &request);
    return 1;
}

__attribute__((constructor)) static void start_settings(void) {
    load();
    fputs(rustcord_hook(functions, FUNCTIONS) ? "RustCord: settings ready\n" : "RustCord: settings did not find all their functions\n", stderr);
}
