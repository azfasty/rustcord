// Nobody sees that you are typing: Phoenix's function that says so does nothing.
#include <stdio.h>
#include "rustcord.h"

static void type(void *client, int kind, size_t channel, const char *text, size_t len, int flag);
static Function type_function = FUNCTION( // text changed in the composer
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x68\x03\x00\x00\x44\x89\x4c\x24\x1c\x4d\x89", type, NULL);

static void type(void *client, int kind, size_t channel, const char *text, size_t len, int flag) {
    if (rustcord_enabled[SILENT_TYPING]) return;
    ((void (*)(void *, int, size_t, const char *, size_t, int))type_function.original)(client, kind, channel, text, len, flag);
}

__attribute__((constructor)) static void start_silent_typing(void) {
    fputs(rustcord_hook(&type_function, 1) ? "RustCord: silent-typing ready\n" : "RustCord: silent-typing did not find its function\n", stderr);
}
