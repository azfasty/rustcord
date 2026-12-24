#include "../plugins/whats-new.c"
#include <assert.h>
#include <stdio.h>

static const char *new_plugins;
static int seen, discord, hooked;
void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin; assert(list == functions && count == 3); hooked++; }
char *rustcord_news(void) { return new_plugins ? strdup(new_plugins) : NULL; }
void rustcord_news_seen(void) { seen++, new_plugins = NULL; }

// Discord's functions: the dates are days.
static int is_for_user;
static char shown[64];
static uint64_t kind;
static void *fake_choose(String *out, const void *list, const char *last, size_t len, const char *user, size_t user_len) {
    assert(list == &discord && !strncmp(user, "7", user_len));
    *out = is_for_user && last ? (String){len, last, len} : (String){NONE, NULL, 0};
    return out;
}
static int fake_keep(void *to, const News *news) { assert(to == &discord && news->id.at[0] == '9'); kind = news->image_kind; return snprintf(shown, sizeof shown, "%.*s", (int)news->text.len, news->text.at), 1; }
static Dates *fake_compare(Dates *out, const char *date, size_t len, const char *last, size_t last_len) {
    assert(len == 1 && (!last || last_len == 1));
    *out = (Dates){1, date[0], last ? 1 : 2, last ? last[0] : 0};
    return out;
}

// Discord starts. Returns the text of the window, or NULL if it stays closed.
static const char *start(const char *last, const char *date, const char *seen_date) {
    String id;
    Dates dates;
    assert(choose(&id, &discord, last, last ? 2 : 0, "7", 1) == &id);
    if (id.capacity == NONE) return NULL;
    assert(id.len == 2 && !memcmp(id.at, "99", 2));
    News news = {1, {5, "image", 5}, id, {1, date, 1}, {6, "theirs", 6}, {2, "en", 2}};
    keep(&discord, &news);
    assert(compare(&dates, date, 1, seen_date, seen_date ? 1 : 0) == &dates);
    return dates.is_date == 1 && dates.is_seen_date == 1 && (int64_t)dates.date > (int64_t)dates.seen_date ? shown : NULL;
}

int main(void) {
    rustcord_start_whats_new();
    assert(hooked == 1);
    functions[CHOOSE].original = fake_choose, functions[KEEP].original = fake_keep, functions[COMPARE].original = fake_compare;

    // Without new plugins, nothing changes.
    assert(!start("99", "3", "2"));
    is_for_user = 1;
    assert(!strcmp(start("99", "3", "2"), "theirs") && kind == 1 && !start("99", "3", "3") && !start("99", "3", NULL) && !start(NULL, "3", "3"));
    // Discord's own news come first, then ours, once.
    new_plugins = "ours";
    assert(!strcmp(start("99", "3", "2"), "theirs") && !seen);
    assert(!strcmp(start("99", "3", "3"), "ours") && seen == 1 && kind == NO_IMAGE);
    assert(!start("99", "3", "3") && !text);
    // Someone who never saw any, and someone whom Discord's are not for.
    new_plugins = "ours";
    assert(!strcmp(start("99", "3", NULL), "ours") && seen == 2);
    new_plugins = "ours", is_for_user = 0;
    assert(!start(NULL, "3", "2") && !strcmp(start("99", "3", "2"), "ours") && seen == 3 && !start("99", "3", "2"));
}
