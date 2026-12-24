#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef _WIN32
#include "missing.h"
#define SYSTEM(linux_one, windows_one) windows_one
#else
#define SYSTEM(linux_one, windows_one) linux_one // Discord is not compiled in the same way for both.
#endif

// The first three are on the RustCord page of the settings, the others on the Plugins page.
enum { CUSTOM_CSS, BLOCK_ANALYTICS, AUTOMATIC_UPDATES, MESSAGE_LOGGER, SILENT_TYPING, NO_REPLY_MENTION, CLEAR_URLS, ANONYMISE_FILE_NAMES, UNINDENT, SEND_TIMESTAMPS, PLATFORM_VIEWER, RELATIONSHIP_NOTIFIER, CALL_TIMER, READ_ALL_NOTIFICATIONS, NO_F1, NEW_SESSIONS, PROFILE_PRESETS, PLUGINS };
#pragma GCC visibility push(hidden)
extern int rustcord_enabled[PLUGINS];

// One of Discord's functions. The code is how it starts, where ?? is any byte: addresses change with
// each version. On Linux, a hook gets the calls made through pointers. If there are direct calls too, moved is
// how many of its first bytes can run elsewhere, at least 14, and the code itself is changed. When two
// versions of Discord start a function differently, the code is one, a |, then the other. A list has the
// same code as many times as Discord can, and gets them in their order: the last ones can stay NULL.
// Without a name, it can stay NULL too: only some versions have it.
typedef struct { const char *name, *code; void *hook; int moved; void *original; } Function;

// Tells the user that a plugin does not find something in this version of Discord.
void rustcord_missing(const char *plugin, const char *name);
// Finds the functions and returns how many are missing.
int rustcord_find(const char *plugin, Function *functions, int count);
// Starts sending calls to the hooks of the functions that were found.
void rustcord_replace(Function *functions, int count);
// Both, unless a function is missing.
void rustcord_hook(const char *plugin, Function *functions, int count);
// What a function calls or points to at an offset, for functions that look like others. Its code must
// cover the instruction.
void *rustcord_called(const Function *function, size_t offset);
// Calls one of Discord's functions that gives two values at once, with up to six arguments.
typedef struct { uint64_t words[2]; } Pair;
Pair rustcord_pair(void *function, const uint64_t arguments[6]);
// Two functions that several plugins need. The second one is not called: it tells where a client keeps its state.
#define WINDOW_STATE_CODE \
    SYSTEM("55 41 57 41 56 41 55 41 54 53 48 83 ec 48 48 89 f3 44 8b a7 ?? ?? 00 00 44 8b af ?? ?? 00 00 0f 10 87 ?? ?? 00 " \
    "00 0f 10 8f ?? ?? 00 00 48 8d 7c 24 20", \
    "41 57 41 56 56 57 55 53 48 83 ec ?? 48 89 d6 8b a9 ?? ?? 00 00 44 8b b9 ?? ?? 00 00 0f 10 81 ?? ?? 00 00 0f 10 89 ?? " \
    "?? 00 00 48 8d 4c 24 40")
#define READ_STATE_CODE \
    SYSTEM("41 57 41 56 41 54 53 48 83 ec ?? 49 89 ce 49 89 d7 48 89 fb 48 8b 06 48 8b b0 ?? ?? 00 00 48 83 c6 10", \
    "55 41 56 56 57 53 48 83 ec ?? 48 8d 6c 24 60 48 c7 45 f8 fe ff ff ff 4c 89 cf 4c 89 c3 48 89 ce 4c 8b 45 50 48 8b 02 " \
    "48 8b 90 ?? ?? 00 00 48 83 c2 10")
#define STATE_PLACE SYSTEM("48 8b 06 48 8b b0", "48 8b 02 48 8b 90")
// The number that follows some code near the start of a function, such as where Discord keeps something,
// or 0 if that code is not there.
int rustcord_number(const Function *function, const char *code);
// Discord's number for one of its icons, by its name. NO_ICON if there is none, which menus accept.
enum { NO_ICON = 0xffff };
int rustcord_icon(const char *name);
// Finds bytes in Discord's data, after a previous result if there is one.
void *rustcord_search(const void *previous, const void *bytes, size_t len);
void rustcord_write(void *at, const void *bytes, size_t len);

// What Discord's server tells: the name of the event, and its JSON.
typedef struct { const char *name; size_t name_len; const char *json; size_t json_len; } Event;
typedef void *(*EventHandler)(void *out, void *state, Event *event, void *extra);
// Replaces what handles an event. Returns what did before, to be called next, or NULL if there is no such event.
EventHandler rustcord_on(const char *event, EventHandler handler);
// Whose state it is, since Discord keeps several accounts connected: the id of the user.
static inline uint64_t rustcord_user(const void *state) { return ((const uint64_t *)state)[6]; }

// The accounts that are connected, from the thread of the window. They can only be used until it returns.
typedef struct { char *at; uint64_t user; } Client;
int rustcord_clients(void *app, Client clients[16]);
// The account that a window shows. Returns 0 if there is none.
int rustcord_shown_client(void *window, void *app, Client *client);
// Asks something of Discord's server as an account, and returns 0 if it cannot. The JSON can be NULL. The answer comes
// on another thread. Its status is 0 if there is none, and its message is why Discord refuses, or empty. The account
// can be asked for something else until the handler returns.
enum { GET = 1, PUT = 3, PATCH = 8 };
typedef struct { int status; const char *json; size_t len; const char *message; const Client *client; } Answer;
typedef void (*AnswerHandler)(const Answer *answer, void *data);
int rustcord_request(const Client *client, int method, const char *path, const char *json, AnswerHandler answer, void *data);
// Shows a message at the top of Discord's window, once someone uses it. Errors are red and have their own icon.
void rustcord_show(int is_error, const char *icon, const char *text);
int rustcord_is_showing(void); // If some are not shown yet.
// Compares the devices that use each account with the known ones, when it is time.
void rustcord_check_sessions(void *app);
// Tells which device this is, when an account connects.
void rustcord_know_session(const char *ready, size_t len);

// The saved profiles. A list stays in memory after a new one replaces it, since Discord may still show its texts.
typedef struct { const char *name, *content, *apply_id, *delete_id; int color; } Preset; // The color is -1 if there is none.
const Preset *rustcord_presets(size_t *count);
// What is being done, in a few words, or NULL. The three functions below then do nothing.
const char *rustcord_preset_state(void);
void rustcord_save_preset(void *window, void *app);
void rustcord_apply_preset(const char *name, void *window, void *app);
void rustcord_delete_preset(const char *name);

// The path of a file of ~/.config/rustcord.
void rustcord_path(char path[4096], const char *name);
#ifdef __linux__
// Runs a shell command, where $0 is the argument, and returns its status, or -1.
int rustcord_run(const char *command, const char *argument);
#endif
// Downloads a file, which only replaces the old one once it is complete. Returns 0 if that worked.
int rustcord_download(const char *url, const char *path);
// Opens a file, a folder or a link with the program of the user for it.
void rustcord_open(const char *what);
// Shows a notification of the desktop.
void rustcord_notify(const char *text);
// Shows one with a button, and waits until it is gone. Returns 1 if someone clicked.
int rustcord_ask(const char *text, const char *button);
// The seconds since a time in milliseconds. Discord draws the view that asks again at each new second.
int64_t rustcord_count_seconds(const char *id, int64_t since, void *window, void *app);
// Quits Discord and opens it again.
void rustcord_restart(void);
// Installs a new version of RustCord if there is one. These are the numbers that update.sh gives.
enum { UPDATED, UP_TO_DATE, UNREACHABLE, FAILED, NOT_FROM_GITHUB };
int rustcord_update(int is_start);
// The same in the background. Once that is done, restarts Discord.
void rustcord_check_for_updates(void);
// What the last check found, in a few words, or NULL, and if there is a new version that waits for a restart.
const char *rustcord_update_state(void);
int rustcord_is_updated(void);
// The plugins that were added since the last start, as text for Discord's window of news, or NULL. To be freed.
char *rustcord_news(void);
// Does not show them again.
void rustcord_news_seen(void);
// Downloads the list of badges again, in the background.
void rustcord_refresh_badges(void);
// The names of a group of supporters, from the same list, or NULL. To be freed.
char *rustcord_supporters(const char *group);
// The ids of the servers a user of this computer is in, or NULL. To be freed.
uint64_t *rustcord_servers(uint64_t user, size_t *count);

void rustcord_load_settings(void);
int rustcord_update_at_start(void); // Returns 1 if there is a new version, which this one has to leave the place to.
void rustcord_start_settings(void);
void rustcord_start_updates(void);
void rustcord_start_whats_new(void);
void rustcord_start_custom_css(void);
void rustcord_start_block_analytics(void);
void rustcord_start_badges(void);
void rustcord_start_message_logger(void);
void rustcord_start_silent_typing(void);
void rustcord_start_no_reply_mention(void);
void rustcord_start_clear_urls(void);
void rustcord_start_anonymise_file_names(void);
void rustcord_start_platform_viewer(void);
void rustcord_start_relationship_notifier(void);
void rustcord_start_call_timer(void);
void rustcord_start_read_all_notifications(void);
void rustcord_start_no_f1(void);
void rustcord_start_client(void);
void rustcord_start_new_sessions(void);
#pragma GCC visibility pop
