#pragma once
#include "rustcord.h"

// What linux.c and windows.c do in their own way for rustcord.c.
#pragma GCC visibility push(hidden)
typedef struct { char *start, *end; int is_code, has_pointers; } Part;
typedef struct {
    Part parts[24];
    int count;
    const unsigned char *list; // Of where its functions start, for its error handling.
    size_t functions;
} Program;
const Program *rustcord_program(void); // Discord itself.
const unsigned char *rustcord_function(size_t index); // Where one of its functions starts, or NULL.

// Starts all plugins. Without an update, a second crash in a row turns them off once.
void rustcord_start(void);
extern char rustcord_starting[4096]; // A file with one byte for each start that ended in a crash.
#pragma GCC visibility pop
