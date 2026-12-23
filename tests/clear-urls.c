#include "../plugins/clear-urls.c"
#include "../plugins/unindent.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

int rustcord_enabled[PLUGINS];
void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; }
static void *fake_write(char *message, void *out) { return message == out ? message : NULL; }

static void expect(const char *text, const char *expected) {
    size_t len = strlen(text);
    char message[0xe0 + sizeof(String)] = {0}, *exact = malloc(len); // Not terminated: reading past the end is an error.
    memcpy(exact, text, len);
    memcpy(message + 0xe0, &(String){len, exact, len}, sizeof(String));
    assert(write_message(message, message) == message);
    len = ((String *)(message + 0xe0))->len;
    if (len != strlen(expected) || memcmp(exact, expected, len)) {
        fprintf(stderr, "expected %s\n     got %.*s\n", expected, (int)len, exact);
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
    puts("TEST_CLEAR_URLS_OK");
}
