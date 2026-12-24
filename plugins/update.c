// Keeps RustCord up to date with update.sh, which install.sh puts next to the library.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "rustcord.h"

// What update.sh returns, then what else the settings can show.
enum { UPDATED, UP_TO_DATE, UNREACHABLE, FAILED, NOT_FROM_GITHUB, CHECKING, IDLE };
static const char *const names[] = {
    [UPDATED] = "Updated", [UP_TO_DATE] = "Up to date", [UNREACHABLE] = "GitHub did not answer", [FAILED] = "Update failed", [NOT_FROM_GITHUB] = "Not from GitHub",
    [CHECKING] = "Checking", [IDLE] = NULL};
static const char *const texts[] = { // Of the notifications.
    [UPDATED] = "RustCord was updated. Restart Discord to use the new version.",
    [UP_TO_DATE] = "RustCord is up to date.",
    [UNREACHABLE] = "GitHub did not answer. Try again later.",
    [FAILED] = "There is a new version of RustCord, but it could not be installed.",
    [NOT_FROM_GITHUB] = "This version of RustCord is not from GitHub, so it does not update itself.",
};
static _Atomic int state = IDLE;
static int at_start = UNREACHABLE;

static int update(const char *command) {
    char path[4096];
    Dl_info library;
    if (!dladdr(texts, &library) || !strchr(library.dli_fname, '/')) return FAILED;
    snprintf(path, sizeof path, "%.*s/update.sh", (int)(strrchr(library.dli_fname, '/') - library.dli_fname), library.dli_fname);
    if (access(path, F_OK)) return NOT_FROM_GITHUB;
    int result = rustcord_run(command, path);
    return result < 0 || result > NOT_FROM_GITHUB ? FAILED : result;
}

static int update_now(void) { return update("LD_PRELOAD= exec sh \"$0\" now"); }

// Discord restarts if the notification is clicked. Old versions of notify-send cannot tell.
static void tell(void) {
    state = UPDATED;
    if (!rustcord_run("if notify-send --help | grep -q -e --action; then [ \"$(notify-send -a RustCord -A default='Restart Discord' "
        "-A restart='Restart Discord' RustCord \"$0\")\" ]; else notify-send -a RustCord RustCord \"$0\"; false; fi", texts[UPDATED])) rustcord_restart();
}

static void *check(void *unused) {
    int result = update_now();
    if (result != UPDATED) { state = result; rustcord_notify(texts[result]); }
    else tell();
    return unused;
}

static void *keep_updated(void *unused) {
    for (int result = at_start;;) {
        sleep(result == UNREACHABLE ? 300 : 3600);
        if (rustcord_enabled[AUTOMATIC_UPDATES] && (result = update_now()) == UPDATED) tell();
    }
    return unused;
}

static void start(void *(*function)(void *)) {
    pthread_t thread;
    if (!pthread_create(&thread, NULL, function, NULL)) pthread_detach(thread);
}

const char *rustcord_update_state(void) { return names[state]; }
int rustcord_is_updated(void) { return state == UPDATED; }

void rustcord_check_for_updates(void) {
    if (state == UPDATED) rustcord_restart();
    if (state == UPDATED || state == CHECKING) return;
    state = CHECKING;
    start(check);
}

void rustcord_update_at_start(char **arguments) {
    // Discord starts again at once, with the new library.
    if (rustcord_enabled[AUTOMATIC_UPDATES] && (at_start = update("LD_PRELOAD= exec sh \"$0\" start")) == UPDATED) execv("/proc/self/exe", arguments);
}

void rustcord_start_updates(void) { start(keep_updated); }
