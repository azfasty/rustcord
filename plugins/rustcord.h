// What the plugins share.
#pragma once
#include <stddef.h>

enum { MESSAGE_LOGGER, SILENT_TYPING, NO_REPLY_MENTION, CLEAR_URLS, ANONYMISE_FILE_NAMES, UNINDENT, PLUGINS };
#pragma GCC visibility push(hidden)
extern int rustcord_enabled[PLUGINS];

// One of Phoenix's functions, found by how its code starts. If there is a hook, it gets the calls.
typedef struct { const char *bytes; size_t len; void *hook, *original; } Function;
#define FUNCTION(bytes, ...) {bytes, sizeof bytes - 1, __VA_ARGS__}

// Finds all the functions and only then installs the hooks. Returns whether it did.
int rustcord_hook(Function *functions, int count);
#pragma GCC visibility pop
