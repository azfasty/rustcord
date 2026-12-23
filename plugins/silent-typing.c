// Nobody sees that you are typing: Phoenix's function that says so does nothing.
#include "rustcord.h"

static void type(void *client, int kind, size_t channel, const char *text, size_t len, int flag);
static Function type_function = {"text changed in the composer",
    "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 44 89 4c 24 2c 4d 89 c5 48 89 cb 49 89 d7 89 f5", type, 0, NULL};

static void type(void *client, int kind, size_t channel, const char *text, size_t len, int flag) {
    if (rustcord_enabled[SILENT_TYPING]) return;
    ((void (*)(void *, int, size_t, const char *, size_t, int))type_function.original)(client, kind, channel, text, len, flag);
}

void rustcord_start_silent_typing(void) { rustcord_hook("SilentTyping", &type_function, 1); }
