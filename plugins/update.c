// Keeps RustCord up to date.
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "rustcord.h"

enum { CHECKING = NOT_FROM_GITHUB + 1, IDLE }; // What else the settings can show.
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

static void offer_restart(void) {
    state = UPDATED;
    if (rustcord_ask(texts[UPDATED], "Restart Discord")) rustcord_restart();
}

static void *check(void *unused) {
    int result = rustcord_update(0);
    if (result != UPDATED) { state = result; rustcord_notify(texts[result]); }
    else offer_restart();
    return unused;
}

static void *keep_updated(void *unused) {
    for (int result = at_start;;) {
        sleep(result == UNREACHABLE ? 300 : 3600);
        if (rustcord_enabled[AUTOMATIC_UPDATES] && (result = rustcord_update(0)) == UPDATED) offer_restart();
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

int rustcord_update_at_start(void) { return rustcord_enabled[AUTOMATIC_UPDATES] && (at_start = rustcord_update(1)) == UPDATED; }
void rustcord_start_updates(void) { start(keep_updated); }
