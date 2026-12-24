// Shows the new plugins when Discord starts, in the window that Discord has for its own news.
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rustcord.h"

typedef struct { size_t capacity; const char *at; size_t len; } String; // Rust's.
typedef struct { uint64_t image_kind; String image, id, date, text, language; } News;
typedef struct { uint64_t is_date, date, is_seen_date, seen_date; } Dates; // Instead of 0 or 1, is_seen_date is 2 if there were never any news.
#define NONE (~UINT64_C(0)) // As a capacity.
enum { NO_IMAGE = 2 };

static void *choose(String *out, const void *list, const char *last, size_t last_len, const char *user, size_t user_len);
static int keep(void *discord, const News *news);
static Dates *compare(Dates *out, const char *date, size_t len, const char *seen, size_t seen_len);

enum { CHOOSE, KEEP, COMPARE, FUNCTIONS };
static Function functions[FUNCTIONS] = {
    [CHOOSE] = {"news to show at start",
        SYSTEM("41 57 41 56 41 55 41 54 53 48 83 ec 20 48 89 fb 48 85 d2 0f 84 ?? ?? ?? ?? 4d 89 cc 4d 89 c5 49 89 ce 49 89 d7 48 "
        "89 f7 48 89 d6 48 89 ca ff 15 ?? ?? ?? ?? 48 85 c0 0f 84 ?? ?? ?? ?? 48 8d 35 ?? ?? ?? ?? ba 0f 00 00 00 48 89 c7 "
        "ff 15 ?? ?? ?? ??",
        "41 57 41 56 56 57 53 48 83 ec ?? 48 89 ce 4d 85 c0 74 ?? 4c 89 cf 4c 89 c3 48 89 d1 4c 89 c2 4d 89 c8 e8 ?? ?? ?? ?? "
        "48 85 c0 74 ?? 48 8d 15 ?? ?? ?? ?? 41 b8 0f 00 00 00 48 89 c1 e8 ?? ?? ?? ??"), choose, 0, NULL},
    [KEEP] = {"keep the news",
        SYSTEM("55 41 57 41 56 41 54 53 48 81 ec 80 00 00 00 49 89 f7 48 89 fb ff 15 ?? ?? ?? ?? 49 89 c6 b1 01 31 c0 f0 41 0f b0 "
        "0e 75 ?? 4d 8b a6 e8 00 00 00 48 89 e7 4c 89 fe e8 ?? ?? ?? ?? 4c 89 f7",
        "55 41 56 56 57 53 48 81 ec b0 00 00 00 48 8d ac 24 80 00 00 00 48 c7 45 28 fe ff ff ff 48 89 d7 48 89 ce e8 ?? ?? ?? "
        "?? 48 89 c3 b1 01 31 c0 f0 0f b0 0b 75 ?? 48 89 5d 20 4c 8b b3 e8 00 00 00"), keep, 0, NULL},
    [COMPARE] = {"are the news new",
        SYSTEM("41 57 41 56 41 55 41 54 53 4d 89 c4 49 89 cd 48 89 fb 48 89 f7 48 89 d6 e8 ?? ?? ?? ?? 49 89 c6 49 89 d7 4d 85 ed "
        "74 ?? 4c 89 ef 4c 89 e6 e8 ?? ?? ?? ?? eb ?? b8 02 00 00 00 4c 89 33",
        "41 56 56 57 53 48 83 ec 28 4d 89 ce 48 89 ce 48 89 d1 4c 89 c2 e8 ?? ?? ?? ?? 48 89 c7 48 89 d3 4d 85 f6 74 ?? 48 8b "
        "54 24 70 4c 89 f1 e8 ?? ?? ?? ?? eb ?? b8 02 00 00 00 48 89 3e"), compare, 0, NULL},
};
static char *text; // Ours.
static int is_only_ours;
static void *kept_by;
static const News *kept;

// First, Discord looks for its last news, but only if they are for this user. Ours always are.
static void *choose(String *out, const void *list, const char *last, size_t last_len, const char *user, size_t user_len) {
    static char id[32];
    ((void *(*)(String *, const void *, const char *, size_t, const char *, size_t))functions[CHOOSE].original)(out, list, last, last_len, user, user_len);
    if (!text) text = rustcord_news();
    is_only_ours = text && out->capacity == NONE && last && last_len <= sizeof id;
    if (is_only_ours) memcpy(id, last, last_len), *out = (String){0, id, last_len}; // Without a capacity, Rust does not free it.
    return out;
}

// Then it downloads and keeps them.
static int keep(void *discord, const News *news) {
    kept_by = discord, kept = news;
    return ((int (*)(void *, const News *))functions[KEEP].original)(discord, news);
}

// Last, it only opens the window if they are newer than the last ones that the user saw. If they are not, ours replace them.
static Dates *compare(Dates *out, const char *date, size_t len, const char *seen, size_t seen_len) {
    ((Dates *(*)(Dates *, const char *, size_t, const char *, size_t))functions[COMPARE].original)(out, date, len, seen, seen_len);
    int is_new = out->is_date == 1 && out->is_seen_date == 1 && (int64_t)out->date > (int64_t)out->seen_date;
    if (!text || !kept || (is_new && !is_only_ours)) return out;
    News ours = *kept;
    ours.image_kind = NO_IMAGE;
    ours.text = (String){0, text, strlen(text)};
    keep(kept_by, &ours); // It makes a copy.
    free(text);
    text = NULL, kept = NULL;
    rustcord_news_seen();
    *out = (Dates){1, 1, 1, 0};
    return out;
}

void rustcord_start_whats_new(void) { rustcord_hook("What's New", functions, FUNCTIONS); }
