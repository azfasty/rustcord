// Keeps Discord from sending what you do, how it runs and its crash reports.
#include <stddef.h>
#include "rustcord.h"

static size_t track(size_t a, char *client, size_t c, size_t d, size_t e, size_t f, size_t g, size_t h, size_t i, size_t j, size_t k, size_t l);
static int send_metrics(void *task, void *context);

enum { TRACK, SEND_METRICS, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [TRACK] = {"track an event",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4c 89 4c 24 08 ?? 89 ?? 48 89 8c 24 ?? ?? 00 00 4c 89 84 "
        "24 ?? ?? 00 00 48 89",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 49 89 "
        "cf 48 8b bd ?? ?? ?? ?? 4c 89 4d b0 48 89 7d b8"), track, 0, NULL},
    [SEND_METRICS] = {"send metrics",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 f6 48 89 fb 0f b6 87 ?? 03 00 00 48 8d 0d ?? ?? ?? "
        "?? 48 63 04 81 48 01 c8 ff e0 c6 83 ?? 03 00 00 01 be ?? ?? 00 00 48 03 73 60",
        "55 41 57 41 56 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 89 d6 49 "
        "89 ca 0f b6 81 ?? ?? ?? ?? 48 8d 0d ?? ?? ?? ?? 48 63 04 81 48 01 c8 4c 89 95 ?? ?? ?? ?? ff e0 41 c6 82 ?? ?? ?? ?? 01 "
        "ba ?? ?? 00 00 49 03 52 60"), send_metrics, 0, NULL},
};

// Discord has its own switch, which everything that records an event reads. The function starts with it.
static int allowed;
static size_t track(size_t a, char *client, size_t c, size_t d, size_t e, size_t f, size_t g, size_t h, size_t i, size_t j, size_t k, size_t l) {
    if (rustcord_enabled[BLOCK_ANALYTICS]) client[allowed] = 0;
    return ((size_t (*)(size_t, char *, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t, size_t))functions[TRACK].original)(a, client, c, d, e, f, g, h, i, j, k, l);
}

// A Rust future: 0 is done, and Discord then frees the metrics.
static int send_metrics(void *task, void *context) {
    if (rustcord_enabled[BLOCK_ANALYTICS]) return 0;
    return ((int (*)(void *, void *))functions[SEND_METRICS].original)(task, context);
}

void rustcord_start_block_analytics(void) {
    if (!rustcord_find("Block Discord Analytics", functions, FUNCTIONS)) {
        allowed = rustcord_number(&functions[TRACK], SYSTEM("80 be", "80 ba"));
        if (allowed) rustcord_replace(functions, FUNCTIONS);
        else rustcord_missing("Block Discord Analytics", "switch of the events");
    }
    if (!rustcord_enabled[BLOCK_ANALYTICS]) return;
    // Crash reports go to an address that can never exist.
    static const char host[] = ".ingest.us.sentry.io", nowhere[] = ".ingest.us.s.invalid";
    _Static_assert(sizeof host == sizeof nowhere, "same length");
    char *at = rustcord_search(NULL, host, sizeof host - 1);
    if (at) rustcord_write(at, nowhere, sizeof nowhere - 1);
    else rustcord_missing("Block Discord Analytics", "address of crash reports");
}
