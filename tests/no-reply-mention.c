#include "../plugins/no-reply-mention.c"
#include <assert.h>
#include <stdio.h>

int rustcord_enabled[PLUGINS] = {[NO_REPLY_MENTION] = 1};
void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; }
static Reply saved = {.kind = -1};
static void fake_set(void *client, uint64_t channel, Reply *reply) { (void)client; assert(channel == 5); saved = *reply; }
static void fake_get(Reply *out, void *client, uint64_t channel) { (void)client; assert(channel == 5); *out = saved; }
static int reply_to(uint64_t message, int mention) {
    set_reply(NULL, 5, &(Reply){.kind = 2, .message = message, .mention = mention});
    return saved.mention;
}

int main(void) {
    functions[0].original = fake_set;
    functions[1].original = fake_get;
    assert(!reply_to(1, 1) && reply_to(1, 1) && !reply_to(1, 0)); // New reply, then the button twice.
    assert(!reply_to(2, 1));
    set_reply(NULL, 5, &(Reply){.kind = -1});
    assert(saved.kind == -1 && !reply_to(2, 1)); // Cancelled, then the same again.
    rustcord_enabled[NO_REPLY_MENTION] = 0;
    assert(reply_to(3, 1));
    puts("TEST_NO_REPLY_MENTION_OK");
}
