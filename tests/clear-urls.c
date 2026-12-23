#include "../plugins/clear-urls.c"
#include "../plugins/unindent.c"
#include "../plugins/send-timestamps.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int rustcord_enabled[PLUGINS];
void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; }
static char written[256]; // What Discord sends.
static void *fake_write(char *message, void *out) {
    const String *content = (String *)(message + 0xe0);
    snprintf(written, sizeof written, "%.*s", (int)content->len, content->at);
    return message == out ? message : NULL;
}

static void expect(const char *text, const char *expected) {
    size_t len = strlen(text);
    char message[0xe0 + sizeof(String)] = {0}, *exact = malloc(len); // Not terminated: reading past the end is an error.
    memcpy(exact, text, len);
    memcpy(message + 0xe0, &(String){len, exact, len}, sizeof(String));
    assert(write_message(message, message) == message);
    len = ((String *)(message + 0xe0))->len;
    assert(((String *)(message + 0xe0))->at == exact && len <= strlen(text));
    if (strcmp(written, expected)) {
        fprintf(stderr, "expected %s\n     got %s\n", expected, written);
        abort();
    }
    free(exact);
}

int main(void) {
    function.original = fake_write;
    expect("https://a.com/?utm_source=x", "https://a.com/?utm_source=x"); // Off.
    rustcord_enabled[CLEAR_URLS] = 1;
    const char *const same[] = {"", "h", "https://", "http://a", "https://a.com/?", "hé https://a.com/é?a=1&b=2#c ok", "https://youtu.be/x?t=30",
        "utm_source=x", "https://a.com/?utmost=1", "https://notx.com/?s=1&t=2", "https://a.com/#?utm_source=x", "https://a.com/?a=1&&b", "https://a.com?"};
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) expect(same[i], same[i]);
    expect("https://a.com/?utm_source=x", "https://a.com/");
    expect("https://a.com/?utm_source=x&b=2&fbclid=3&c=4#d", "https://a.com/?b=2&c=4#d");
    expect("see http://a.com/?a=1&utm_source=x, https://youtu.be/v?si=q&t=30 é", "see http://a.com/?a=1, https://youtu.be/v?t=30 é");
    expect("[t](https://x.com/u/status/1?s=20&t=z) <https://www.youtube.com/watch?v=1&feature=s>", "[t](https://x.com/u/status/1) <https://www.youtube.com/watch?v=1>");
    expect("||https://www.amazon.fr/dp/1?pd_rd_w=1&th=1||", "||https://www.amazon.fr/dp/1?th=1||");
    rustcord_enabled[CLEAR_URLS] = 0;
    rustcord_enabled[UNINDENT] = 1;
    const char *const kept[] = {"", "`", "```", "``````", "  a", "```a```", "``` a\n  b", "```c\na\n  b\n```", "```\n\ta\n  b```", "```\n\n```"};
    for (size_t i = 0; i < sizeof kept / sizeof *kept; i++) expect(kept[i], kept[i]);
    expect("  x ```c\n    if (a)\n      b;\n\n  ```  y", "  x ```c\nif (a)\n  b;\n\n```  y");
    expect("```\n\ta\n\t\tb``` ```\n c```", "```\na\n\tb``` ```\nc```");
    rustcord_enabled[UNINDENT] = 0;

    // Times, in summer, then on the night when the clock goes back.
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
    tzset();
    const time_t noon = 1782900000, night = 1792879200; // 2026-07-01 12:00:00 and 2026-10-25 00:00:00.
    assert(next(noon, 14, 30) == noon + 9000 && next(noon + 59, 12, 0) == noon && next(noon + 60, 12, 0) == noon + 86400 && next(noon, 0, 5) == noon + 43500);
    assert(next(night, 12, 0) == night + 13 * 3600);
    expect("`14:30`", "`14:30`"); // Off.
    rustcord_enabled[SEND_TIMESTAMPS] = 1;
    const char *const no_time[] = {"", "`", "`1", "`14:3", "`14:30", "`14:30 ", "`14:30 p", "`2:30 pm", "14:30", "``14:30``", "```14:30```", "`24:00`", "`12:60`", "`1430`", "`:30`",
        "`114:30`", "`14:300`", "`13:00 PM`", "`0:10 am`", "`2:30 xm`", "`2:30  pm`", "`14:30``"};
    for (size_t i = 0; i < sizeof no_time / sizeof *no_time; i++) expect(no_time[i], no_time[i]);
    const struct { const char *text; int hour, minute; } times[] = {{"`14:30`", 14, 30}, {"`0:05`", 0, 5}, {"`9h07`", 9, 7}, {"`2:30 PM`", 14, 30}, {"`12:00am`", 0, 0}, {"`12:15 pm`", 12, 15}};
    for (size_t i = 0; i < sizeof times / sizeof *times; i++) {
        char text[64], expected[64];
        snprintf(text, sizeof text, "é %s %s ok", times[i].text, times[i].text);
        long long at = next(time(NULL), times[i].hour, times[i].minute);
        snprintf(expected, sizeof expected, "é <t:%lld:t> <t:%lld:t> ok", at, at);
        expect(text, expected);
    }
    puts("TEST_CLEAR_URLS_OK");
}
