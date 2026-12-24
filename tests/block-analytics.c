#define _GNU_SOURCE
#include "../plugins/block-analytics.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int rustcord_enabled[PLUGINS];
static int missing;
static char address[] = "https://key@o1.ingest.us.sentry.io/2";
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; missing++; }
void *rustcord_search(const void *previous, const void *bytes, size_t len) { assert(!previous); return memmem(address, sizeof address, bytes, len); }
void rustcord_write(void *at, const void *bytes, size_t len) { memcpy(at, bytes, len); }

static int sent;
static size_t fake_track(size_t a, char *client, size_t c, size_t d, size_t e, size_t f, size_t g, size_t h, size_t i, size_t j, size_t k, size_t l) {
    assert(a == 1 && c == 3 && d == 4 && e == 5 && f == 6 && g == 7 && h == 8 && i == 9 && j == 10 && k == 11 && l == 12);
    sent += client[0x74d];
    return 42;
}
static int fake_send(void *task, void *context) { assert(task && context); sent++; return 1; }
static int not_found, place, replaced;
int rustcord_find(const char *plugin, Function *list, int count) {
    (void)plugin;
    assert(list == functions && count == FUNCTIONS);
    list[TRACK].original = fake_track;
    list[SEND_METRICS].original = fake_send;
    return not_found;
}
void rustcord_replace(Function *list, int count) { assert(list == functions && count == FUNCTIONS); replaced++; }
int rustcord_number(const Function *function, const char *code) { assert(function == &functions[TRACK] && !strcmp(code, "80 be")); return place; }

int main(void) {
    static char client[0x800];
    not_found = 1, rustcord_start_block_analytics(), assert(!replaced);
    not_found = 0, rustcord_start_block_analytics(), assert(!replaced && missing == 1);
    place = 0x74d;
    // Turned off, nothing changes.
    client[0x74d] = 1;
    rustcord_start_block_analytics();
    assert(strstr(address, "sentry.io") && replaced == 1 && missing == 1);
    assert(track(1, client, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) == 42 && sent == 1);
    assert(send_metrics(client, client) == 1 && sent == 2);

    rustcord_enabled[BLOCK_ANALYTICS] = 1;
    rustcord_start_block_analytics();
    assert(!strcmp(address, "https://key@o1.ingest.us.s.invalid/2"));
    assert(track(1, client, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12) == 42 && sent == 2);
    assert(send_metrics(client, client) == 0 && sent == 2);
    puts("TEST_BLOCK_ANALYTICS_OK");
}
