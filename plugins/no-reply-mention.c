// Replies do not ping the person, unless you turn the ping on for that reply.
#include <stdint.h>
#include <stdio.h>
#include "rustcord.h"

// A reply being written, as Phoenix lays it out. The kind is -1 if there is none.
typedef struct { int64_t kind; uint64_t unknown[4], message; unsigned char mention, rest[7]; } Reply;
_Static_assert(sizeof(Reply) == 0x38, "Phoenix's size");

static void set_reply(void *client, uint64_t channel, Reply *reply);
static Function functions[] = {
    FUNCTION( // set the reply of a channel
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x00\x00\x00\x49\x89\xd4\x48\x89\xf3\x49"
        "\x89\xfe\x48\x8d\x7c\x24\x30\x4c", set_reply, NULL),
    FUNCTION( // get it
        "\x41\x56\x53\x48\x81\xec\x88\x00\x00\x00\x49\x89\xf6\x48\x89\xfb\x48\x89\x54\x24\x50\x48\x8d\x44", NULL, NULL),
};

// Phoenix also comes here when you click on the ping button: the message is then the same as before.
static void set_reply(void *client, uint64_t channel, Reply *reply) {
    Reply current;
    if (rustcord_enabled[NO_REPLY_MENTION] && reply->kind != -1) {
        ((void (*)(Reply *, void *, uint64_t))functions[1].original)(&current, client, channel);
        if (current.kind == -1 || current.message != reply->message) reply->mention = 0;
    }
    ((void (*)(void *, uint64_t, Reply *))functions[0].original)(client, channel, reply);
}

__attribute__((constructor)) static void start_no_reply_mention(void) {
    fputs(rustcord_hook(functions, 2) ? "RustCord: no-reply-mention ready\n" : "RustCord: no-reply-mention did not find its functions\n", stderr);
}
