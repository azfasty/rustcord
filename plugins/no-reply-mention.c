// Replies do not ping the person, unless you turn the ping on for that reply.
#include <stdint.h>
#include "rustcord.h"

// A reply being written, as Phoenix lays it out. The kind is -1 if there is none.
typedef struct { int64_t kind; uint64_t unknown[4], message; unsigned char mention, rest[7]; } Reply;
_Static_assert(sizeof(Reply) == 0x38, "Phoenix's size");

static void set_reply(void *client, uint64_t channel, Reply *reply);
static Function functions[] = {
    {"set the reply of a channel",
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 d4 48 89 f3 49 89 fe 48 8d 7c 24 30 4c 89 f6 48 89 "
        "da", set_reply, 0, NULL},
    {"get the reply of a channel",
        "41 56 53 48 81 ec ?? ?? ?? ?? 49 89 f6 48 89 fb 48 89 54 24 50 48 8d 44 24 50 48 89 04 24 48 8b 05 ?? ?? ?? "
        "??", NULL, 0, NULL},
};

// The ping button also comes here, with the same message as before.
static void set_reply(void *client, uint64_t channel, Reply *reply) {
    Reply current;
    if (rustcord_enabled[NO_REPLY_MENTION] && reply->kind != -1) {
        ((void (*)(Reply *, void *, uint64_t))functions[1].original)(&current, client, channel);
        if (current.kind == -1 || current.message != reply->message) reply->mention = 0;
    }
    ((void (*)(void *, uint64_t, Reply *))functions[0].original)(client, channel, reply);
}

void rustcord_start_no_reply_mention(void) { rustcord_hook("NoReplyMention", functions, 2); }
