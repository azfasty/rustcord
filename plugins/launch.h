#pragma once
// What windows.c and launcher.c share to open Discord with RustCord.
#include <wchar.h>

#pragma GCC visibility push(hidden)
wchar_t *rustcord_wide(const char *text); // To be freed.
// If a command opens Discord, how it does.
enum { DIRECTLY = 1, BY_ITS_UPDATER };
int rustcord_opens_discord(const wchar_t *command);
// Loads a library in a program that did not start yet, and waits until that is done.
void rustcord_load_into(void *process, const wchar_t *library);
unsigned rustcord_first_code(void *process);
// Like rustcord_download, but gives up if nothing comes for some seconds.
int rustcord_fetch(const char *url, const char *path, int seconds);
#define COMMAND L"RUSTCORD_COMMAND" // Discord's environment has the command that opened it.
#pragma GCC visibility pop
