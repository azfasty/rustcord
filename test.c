#include "plugins/message-logger.c"
#include <assert.h>

static char last[4096];
static void *fake(void *out, void *state, Event *event, void *extra) {
    (void)out, (void)state, (void)extra;
    snprintf(last, sizeof last, "%.*s %.*s", (int)event->name_len, event->name, (int)event->json_len, event->json);
    return NULL;
}
static Entry table[] = {
    {"MESSAGE_CREATE", 14, fake}, {"MESSAGE_DELETE", 13, NULL}, {"MESSAGE_DELETE_BULK", 18, NULL}, {"MESSAGE_UPDATE", 14, fake},
};
static void send(int i, const char *name, const char *json) {
    Event event = {name, strlen(name), json, strlen(json)};
    ((Entry *volatile)table)[i].handler(NULL, NULL, &event, NULL);
    assert(event.name == name && event.json == json);
}
int main(void) {
    assert(((Entry *volatile)table)[1].len == 14);
    send(0, "MESSAGE_CREATE", "{\"author\":{\"id\":\"9\",\"content\":\"no\"},\"content\":\"# hey \\\"b\\\" <@1> 2. http://a/b\\n\\n```js\\nx\",\"id\":\"4194304\"}");
    send(1, "MESSAGE_DELETE", "{\"id\":\"4194304\",\"channel_id\":\"2\",\"guild_id\":\"3\"}");
    assert(!strcmp(last, "MESSAGE_UPDATE {\"id\":\"4194304\",\"channel_id\":\"2\",\"guild_id\":\"3\",\"content\":\""
        "# hey" MARK " \\\"b\\\" <@1> 2. http://a/b " MARK LINE_MARK "\\n\\n```js\\nx" MARK " " MARK LINE_MARK "\"}"));

    Run runs[2] = {{{1, 1, 1, 1}, "x"}, {{1, 1, 1, 1}, "y"}};
    unsigned char text[24] = {sizeof MARK, 'a'};
    assert(rustcord_runs(text, runs, 2) == runs);
    memcpy(text + 2, MARK, strlen(MARK));
    const Run *red = rustcord_runs(text, runs, 2);
    assert(red != runs && red[1].color[0] == 0 && red[1].rest[0] == 'y' && runs[1].color[0] == 1);
    send(1, "MESSAGE_DELETE", "{\"id\":\"99\",\"channel_id\":\"2\"}");
    assert(strstr(last, "MESSAGE_UPDATE {\"id\":\"99\",\"channel_id\":\"2\",\"embeds\":"));
    send(1, "MESSAGE_DELETE", "{\"id\":\"");
    send(0, "MESSAGE_CREATE", "");
    puts("TEST_C_OK");
}
