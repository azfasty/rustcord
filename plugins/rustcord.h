#pragma once
#include <stddef.h>

enum { MESSAGE_LOGGER, SILENT_TYPING, NO_REPLY_MENTION, CLEAR_URLS, ANONYMISE_FILE_NAMES, UNINDENT, PLUGINS };
#pragma GCC visibility push(hidden)
extern int rustcord_enabled[PLUGINS];

// One of Discord's functions. The code is how it starts, where ?? is any byte: addresses change with
// each version. A hook gets the calls made through pointers. If there are direct calls too, moved is
// how many of its first bytes can run elsewhere, at least 14, and the code itself is changed.
typedef struct { const char *name, *code; void *hook; int moved; void *original; } Function;

// Tells the user that a plugin does not find something in this version of Discord.
void rustcord_missing(const char *plugin, const char *name);
// Finds the functions and returns how many are missing.
int rustcord_find(const char *plugin, Function *functions, int count);
// Starts sending calls to the hooks of the functions that were found.
void rustcord_replace(Function *functions, int count);
// Both, unless a function is missing.
void rustcord_hook(const char *plugin, Function *functions, int count);

void rustcord_start_settings(void);
void rustcord_start_message_logger(void);
void rustcord_start_silent_typing(void);
void rustcord_start_no_reply_mention(void);
void rustcord_start_clear_urls(void);
void rustcord_start_anonymise_file_names(void);
#pragma GCC visibility pop
