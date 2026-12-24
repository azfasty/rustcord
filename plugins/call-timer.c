// Shows for how long you have been in a voice channel or a call, after "Voice Connected".
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "json.h"
#include "rustcord.h"

// Rust values, as Phoenix lays them out.
typedef struct { size_t capacity; char *at; size_t len; } String;
typedef struct { unsigned char kind, text_kind __attribute__((aligned(8))); const char *text; size_t len; uint64_t unknown; } ElementId;
_Static_assert(offsetof(ElementId, text) == 0x10 && sizeof(ElementId) == 0x28, "Phoenix's sizes");
enum { NAME = 2, STATIC = 0x18 };
enum { VOICE_CONNECTED = 1, VIDEO_CONNECTED };

static void *draw_panel(void *out, void *state, unsigned char a, unsigned char b, void *window, void *app);
static void *status_text(String *out, unsigned char status, const void *language);
enum { PANEL, STATUS, BANNER, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [PANEL] = {"draw the voice panel",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 ce 4c 89 c3 89 cd 41 89 d7 48 89 74 24 28 48 89 7c 24 30 4c 89 "
        "c7 4c 89 ce ff 15 ?? ?? ?? ??",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 44 0f 29 8d ?? ?? ?? ?? 44 0f 29 85 ?? "
        "?? ?? ?? 0f 29 bd ?? ?? ?? ?? 0f 29 b5 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 44 89 cb 44 89 c7 48 89 95 ?? ?? ?? "
        "?? 48 89 8d ?? ?? ?? ??"), draw_panel, 0, NULL},
    [STATUS] = {"status of the call", // The second one is 3 bytes longer.
        SYSTEM("55 41 57 41 56 41 54 53 48 83 ec 70 49 89 f6 48 89 fb 4c 8d 7c 24 38 4c 89 ff ff 15 ?? ?? ?? ?? 41 8a 6f 10 45 8a 67 11 "
        "48 8d 15 ?? ?? ?? ?? 4c 8d 7c 24 38 4c 89 ff 4c 89 f6 ff 15 ?? ?? ?? ?? 49 8b 17 48 83 c2 10 41 0f b6 f4 48 8d 7c 24 08 "
        "ff 15 ?? ?? ?? ?? 48 8b 74 24 10 48 8b 54 24 18 48 8d 7c 24 58 ff 15 ?? ?? ?? ?? 48 8b 44 24 68 48 89 44 24 30 0f 10 44 "
        "24 58 0f 29 44 24 20 48 8d 7c 24 08 e8 ?? ?? ?? ??|"
        "55 41 57 41 56 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 f6 48 89 fb 4c 8d 7c 24 58 4c 89 ff ff 15 ?? ?? ?? ?? 41 8a 6f 10 45 "
        "8a 67 11 48 8d 15 ?? ?? ?? ?? 4c 8d 7c 24 58 4c 89 ff 4c 89 f6 ff 15 ?? ?? ?? ?? 49 8b 17 48 83 c2 10 41 0f b6 f4 48 8d "
        "7c 24 08 ff 15 ?? ?? ?? ?? 48 8b 74 24 10 48 8b 54 24 18 48 8d 7c 24 40 ff 15 ?? ?? ?? ?? 48 8b 44 24 50 48 89 44 24 30 "
        "0f 10 44 24 40 0f 29 44 24 20 48 8d 7c 24 08 e8 ?? ?? ?? ??",
        "55 41 57 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 10 fe ff ff ff 48 89 d7 48 89 ce 48 8d 5d "
        "c0 48 89 d9 e8 ?? ?? ?? ??"), NULL, 0, NULL},
    [BANNER] = {"draw a banner with a timer",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 cf 49 89 d4 49 89 f5 48 89 fb 48 8b 6e 38 48 8d 7c 24 10 48 89 "
        "2f ff 15 ?? ?? ?? ?? 48 89 44 24 08 48 8d 74 24 18 c6 46 08 18 48 8d 05 ?? ?? ?? ?? 48 89 46 10 48 c7 46 18 0f 00 00 00 "
        "c6 06 02 45 31 f6 4c 89 ef 48 89 ea 31 c9 4d 89 e0 4d 89 f9 ff 15 ?? ?? ?? ??",
        "55 41 57 41 56 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 4c 89 cb 4d "
        "89 c6 49 89 d7 48 89 ce 4c 8b 62 38 48 8d 8d ?? ?? ?? ?? 4c 89 21"), NULL, 0, NULL},
};
static Function text = {"text of the status", NULL, status_text, 0, NULL};
static void *(*window_state)(void *window, void *app);
static void (*drop_text)(String *text);
static void *count_seconds; // Gives a pair: if there are any, and how many.
static EventHandler voice_changed;

static uint64_t channel, user;
static _Atomic int64_t start; // When you joined the channel, or 0.
static int64_t seconds = -1; // Only while the panel is drawn.

static uint64_t number(Span id) { return is_string(id) ? strtoull(id.at + 1, NULL, 10) : 0; }

static void *on_voice(void *out, void *state, Event *event, void *extra) {
    Span json = {event->json, event->json_len};
    uint64_t id = number(get(json, "channel_id")), me = rustcord_user(state);
    // Another account that is connected too can only take the call, not end it.
    if (me && number(get(json, "user_id")) == me && (user == me ? id != channel : id != 0)) {
        struct timespec now;
        clock_gettime(CLOCK_REALTIME, &now);
        channel = id, user = me;
        start = id ? now.tv_sec * 1000ll + now.tv_nsec / 1000000 : 0;
    }
    return voice_changed(out, state, event, extra);
}

int64_t rustcord_count_seconds(const char *id, int64_t since, void *window, void *app) {
    if (!window_state || !count_seconds) return 0;
    const ElementId name = {.kind = NAME, .text_kind = STATIC, .text = id, .len = strlen(id)};
    Pair passed = rustcord_pair(count_seconds, (uint64_t[]){(uint64_t)window_state(window, app), (uint64_t)&name, since, 0, (uint64_t)window, (uint64_t)app});
    return passed.words[0] & 1 ? passed.words[1] : 0;
}

static void *draw_panel(void *out, void *state, unsigned char a, unsigned char b, void *window, void *app) {
    int64_t since = start;
    if (since && rustcord_enabled[CALL_TIMER]) seconds = rustcord_count_seconds("rustcord-call-timer", since, window, app);
    void *result = ((void *(*)(void *, void *, unsigned char, unsigned char, void *, void *))functions[PANEL].original)(out, state, a, b, window, app);
    seconds = -1;
    return result;
}

static void *status_text(String *out, unsigned char status, const void *language) {
    static char longer[256];
    ((void *(*)(String *, unsigned char, const void *))text.original)(out, status, language);
    if (seconds < 0 || (status != VOICE_CONNECTED && status != VIDEO_CONNECTED) || out->len > sizeof longer - 32) return out;
    int hours = seconds / 3600, minutes = seconds / 60 % 60, rest = seconds % 60, len = out->len;
    len = hours ? snprintf(longer, sizeof longer, "%.*s %d:%02d:%02d", len, out->at, hours, minutes, rest) : snprintf(longer, sizeof longer, "%.*s %d:%02d", len, out->at, minutes, rest);
    drop_text(out);
    *out = (String){0, longer, len}; // It is copied at once, and nothing is freed without a capacity.
    return out;
}

void rustcord_start_call_timer(void) {
    if (rustcord_find("CallTimer", functions, FUNCTIONS)) return;
    window_state = rustcord_called(&functions[PANEL], SYSTEM(0x2c, 0x69));
#ifndef _WIN32
    int longer = ((const unsigned char *)functions[STATUS].original)[9] == 0x81 ? 3 : 0;
#endif
    text.original = rustcord_called(&functions[STATUS], SYSTEM(0x50 + longer, 0x5b));
    drop_text = rustcord_called(&functions[STATUS], SYSTEM(0x84 + longer, 0x87));
    count_seconds = rustcord_called(&functions[BANNER], SYSTEM(0x64, 0x7d));
    if (!window_state || !text.original || !drop_text || !count_seconds) { rustcord_missing("CallTimer", "a function that others call"); return; }
    voice_changed = rustcord_on("VOICE_STATE_UPDATE", on_voice);
    if (!voice_changed) { rustcord_missing("CallTimer", "VOICE_STATE_UPDATE"); return; }
    rustcord_replace(&text, 1);
    rustcord_replace(functions, FUNCTIONS);
}
