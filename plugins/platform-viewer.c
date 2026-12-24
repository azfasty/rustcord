// Shows on which devices people are, next to their names. Discord receives this for everyone, but only
// shows phones. The server tag of a user follows their name everywhere, so the devices are hidden at the
// end of its text, as characters that have no shape. Where Discord draws a tag, icons replace them.
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "rustcord.h"

enum { COMPUTER, PHONE, BROWSER, CONSOLE, HEADSET, DEVICES };
static const char *const names[DEVICES] = {"Screen", "MobilePhone", "GlobeEarth", "GameController", "VrHeadset"};
static uint16_t icons[DEVICES];
static const uint32_t colors[] = {0x45a366ff, 0xca9654ff, 0xd83a42ff}; // Online, idle and do not disturb.
#define SIZE 14
#define GAP 2

// Rust values, as Phoenix lays them out. A capacity of -1 is no text, and nobody frees one of 0.
typedef struct { size_t capacity; const char *at; size_t len; } String;
typedef struct { uint64_t shown, server; String text, badge; unsigned char known; } Tag;
typedef struct { String text, badge; uint64_t server; } UserTag; // What Discord makes of it.
typedef struct { uint64_t unknown[5], id, more[9]; const Tag *tag; } User;
// The id of a user is alone in some presences, and in a user in others. 1 is for there, and a has_id of 2 for an error.
typedef struct { uint64_t has_id, id, unknown[2], has_user, user_id, more[18]; unsigned char status, devices[DEVICES]; } Presence;
typedef struct { unsigned char kind; char inside[7]; const char *at; size_t len; } Text; // Up to 23 bytes are inside.
typedef struct { uint64_t words[4]; } Element;
typedef struct { uint64_t words[8]; uint64_t children[9]; } Box;
typedef struct { uint32_t unit; float size; uint32_t colors[4]; uint16_t icon; unsigned char option, has_colors; } Icon;
typedef struct { uint64_t kind, unused[3]; Icon icon; } IconElement;
typedef struct { uint32_t unit; float value; } Length;
typedef struct {
    uint64_t start[0xf8 / 8]; Length shrink; uint64_t before_gap[(0x1b8 - 0x100) / 8]; Length gap[2];
    unsigned char before_display[0x277 - 0x1c8], display, visibility, align;
} Style;
_Static_assert(offsetof(User, id) == 0x28 && offsetof(User, tag) == 0x78 && offsetof(Tag, known) == 0x40 && offsetof(Presence, user_id) == 0x28 && offsetof(Presence, devices) == 0xc1
    && sizeof(Box) == 0x88 && sizeof(IconElement) == 0x40 && sizeof(Icon) == 0x1c && offsetof(Style, shrink) == 0xf8 && offsetof(Style, gap) == 0x1b8
    && offsetof(Style, display) == 0x277 && offsetof(Style, align) == 0x279, "Phoenix's sizes");
enum { FLEX = 1, HIDDEN = 3, CENTER = 4 };

static void *read_presence(Presence *out, void *reader);
static void *user_tag(void *out, const User *user, int in_server, unsigned flags);
static void *tag_element(Element *out, unsigned char *tag);
static void *tag_node(Text *tag, uint64_t server, void *theme, int a, int b, int c, void *look);
static void *card_tag_node(Text *tag, int hovered, void *theme);
static void *member_tag_node(Text *tag, int hovered, void *theme);
static void *friend_tag_node(Text *tag, int hovered, void *theme);
static void *other_tag_node(Text *tag, int hovered, void *theme);
static void *editor_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme);
static void *profile_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme);
static void *embed_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme);
static void *answered_tag_node(const UserTag *tag, int style, void *a, void *theme, int b, int c, float opacity);

// Discord draws with elements in most places, and with nodes in others, such as messages.
enum { READ_PRESENCE, USER_TAG, TAG_ELEMENT, TAG_NODE, CARD_TAG_NODE, MEMBER_TAG_NODE, FRIEND_TAG_NODE, OTHER_TAG_NODE, EDITOR_TAG_NODE, PROFILE_TAG_NODE, EMBED_TAG_NODE,
    ANSWERED_TAG_NODE, NEW_ICON, ADD_CHILD, BOX_USER, SET_ICON, NODE_USER, FUNCTIONS };
// Discord has each of these three times. First in cards, members and mutual friends, and newer ones have a fourth.
#define SMALL_TAG SYSTEM( \
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 48 89 d3 89 f5 49 89 fe 48 8b 47 10 48 89 44 24 50 0f 10 07 0f 29 44 " \
        "24 40 48 8b 47 28 48 89 84 24 90 00 00 00 0f 10 47 18 0f 29 84 24 80 00 00 00 48 8b 47 40 48 89 44 24 70 0f 10 47 30 0f " \
        "29 44 24 60 f3 0f 10 47 48 f3 0f 11 44 24 1c 44 8a ?? 24 60", \
        "55 41 57 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 0f 29 75 ?? 48 c7 45 ?? fe ff ff ff 4c 89 c6 88 " \
        "d3 48 89 cf 48 8b 41 10 48 89 45 ?? 0f 10 01 0f 29 45 ?? 48 8b 41 28 48 89 45 ?? 0f 10 41 18 0f 29 45 ?? 48 8b 41 40 " \
        "48 89 45 ?? 0f 10 41 30 0f 29 45 ?? f3 0f 10 41 48 f3 0f 11 45 ??")
// Then in the editor of your profile, full profiles and profiles in messages.
#define TAG_BUTTON SYSTEM( \
        "55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 4d 89 cf 4c 89 44 24 38 49 89 d6 49 89 f5 48 89 fd 48 8d bc 24 90 00 " \
        "00 00 89 ce 4c 89 ca ff 15 ?? ?? ?? ?? 48 8d 05 ?? ?? ?? ?? 4c 8d 44 24 ?? 49 89 00 49 c7 40 08 11 00 00 00", \
        "55 41 57 41 56 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 0f 29 b5 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? " \
        "fe ff ff ff 4c 89 c6 49 89 d6 49 89 cf 48 8b bd ?? ?? ?? ?? c6 85 ?? ?? ?? ?? 01 48 8d 4d ?? 44 89 ca 49 89 f8 e8 ?? " \
        "?? ?? ?? 90 48 8d 05 ?? ?? ?? ?? 48 8d 8d ?? ?? ?? ?? 48 89 01 48 c7 41 08 11 00 00 00")
static Function functions[FUNCTIONS] = {
    [READ_PRESENCE] = {"presence from JSON",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 49 89 f6 48 89 fb 48 8d bc 24 f8 01 00 00 ff 15 ?? ?? ?? ?? 80 bc 24 "
        "f8 01 00 00 01 75 ?? 48 8b 84 24 00 02 00 00 48 89 43 08 48 c7 03 02 00 00 00 e9",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec 68 04 00 00 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 48 "
        "89 d7 48 89 ce 48 8d 8d 10 01 00 00 e8 ?? ?? ?? ?? 80 bd 10 01 00 00 01 75 ?? 48 8b 85 18 01 00 00 48 89 46 08 48 c7 "
        "06 02 00 00 00 e9"), read_presence, 0, NULL},
    [USER_TAG] = {"tag of a user",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 83 ec 58 48 89 fb f7 c1 80 05 00 00 0f 95 c0 84 c2 0f 85 ?? ?? ?? ?? 48 8b 76 78 48 85 f6",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 83 ec ?? 48 8d 6c 24 ?? 48 c7 45 ?? fe ff ff ff 48 89 ce 41 f7 c1 80 05 00 00 "
        "0f 95 c0 41 84 c0 0f 85 ?? ?? ?? ?? 48 8b 52 78 48 85 d2"),
        user_tag, 0, NULL},
    [TAG_ELEMENT] = {"tag to element",
        SYSTEM("53 48 81 ec ?? ?? ?? ?? 48 89 fb 48 8d bc 24 ?? 03 00 00 ba 18 01 00 00 ff 15 ?? ?? ?? ?? c7 84 24 ?? 04 00 00 00 00 00 "
        "00 48 c7 44 24 18 02 00 00 00 0f 57 c0 0f 11 84 24 ?? 04 00 00 48 c7 44 24 08 00 00 00 00 c6 84 24 ?? 04 00 00 00 48 c7 "
        "84 24 98 02 00 00 02 00 00 00 48 8d 05 ?? ?? ?? ?? 48 89 84 24 ?? 04 00 00 48 c7 84 24 ?? 04 00 00 22",
        "56 48 81 ec ?? ?? ?? ?? 48 89 ce 48 8d 8c 24 ?? 03 00 00 41 b8 18 01 00 00 e8 ?? ?? ?? ?? c7 84 24 ?? 04 00 00 00 00 "
        "00 00 48 c7 44 24 38 02 00 00 00 0f 57 c0 0f 11 84 24 ?? 04 00 00 48 c7 44 24 28 00 00 00 00 c6 84 24 ?? 04 00 00 00 "
        "48 c7 84 24 ?? 02 00 00 02 00 00 00 48 8d 05 ?? ?? ?? ?? 48 89 84 24 ?? 04 00 00 48 c7 84 24 ?? 04 00 00 22"), tag_element, 0, NULL},
    [TAG_NODE] = {"tag to node",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? 44 89 cd 44 89 44 24 28 41 89 cf 49 89 d6 49 89 f4 49 89 fd 48 8d 7c "
        "24 08 ff 15",
        "55 41 57 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 0f 29 b5 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff "
        "ff ff 44 88 cb 4c 89 c6 48 89 d7 48 89 8d ?? ?? ?? ?? c6 85 ?? ?? ?? ?? 01"), tag_node, 0, NULL},
    [CARD_TAG_NODE] = {"tag of a card to node", SMALL_TAG, card_tag_node, 0, NULL},
    [MEMBER_TAG_NODE] = {"tag of a member to node", SMALL_TAG, member_tag_node, 0, NULL},
    [FRIEND_TAG_NODE] = {"tag of a mutual friend to node", SMALL_TAG, friend_tag_node, 0, NULL},
    [OTHER_TAG_NODE] = {"another tag to node", SMALL_TAG, other_tag_node, 0, NULL},
    [EDITOR_TAG_NODE] = {"tag of the profile editor to node", TAG_BUTTON, editor_tag_node, 0, NULL},
    [PROFILE_TAG_NODE] = {"tag of a profile to node", TAG_BUTTON, profile_tag_node, 0, NULL},
    [EMBED_TAG_NODE] = {"tag of an embedded profile to node", TAG_BUTTON, embed_tag_node, 0, NULL},
    [ANSWERED_TAG_NODE] = {"tag of an answered message to node",
        SYSTEM("55 41 57 41 56 41 55 41 54 53 48 81 ec ?? ?? ?? ?? f3 0f 11 44 24 20 45 89 ce 44 89 c5 48 89 4c 24 28 49 89 d7 41 89 f5 "
        "48 89 fb 40 88 6c 24 0f 48 8b 47 30",
        "55 41 57 41 56 41 55 41 54 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 44 0f 29 45 ?? 0f 29 7d ?? 0f 29 75 "
        "?? 48 c7 45 ?? fe ff ff ff 4c 89 4d ?? 4c 89 c3 41 89 d6 48 89 ce 40 8a bd"), answered_tag_node, 0, NULL},
    [NEW_ICON] = {"icon to element",
        SYSTEM("53 48 81 ec ?? ?? ?? ?? 48 89 fb 0f 10 06 0f 10 4e 10 0f 10 56 20 0f 10 5e 30 0f 11 9c 24 ?? 03 00 00 0f 11 94 24 ?? 03 "
        "00 00 0f 11 8c 24 ?? 03 00 00 0f 11 84 24 ?? 03 00 00 c7 84 24 ?? 03 00 00 00 00 00 00 48 c7 44 24 10 02 00 00 00 0f 57 "
        "c0 0f 11 84 24 ?? 03 00 00 48 c7 04 24 00 00 00 00 c6 84 24 ?? 03 00 00 00 48 c7 84 24 90 02 00 00 02 00 00 00 48 8d 05 "
        "?? ?? ?? ?? 48 89 84 24 ?? 03 00 00 48 c7 84 24 ?? 03 00 00 1b",
        "56 48 81 ec ?? ?? ?? ?? 48 89 ce 0f 10 02 0f 10 4a 10 0f 10 52 20 0f 10 5a 30 0f 11 9c 24 ?? 03 00 00 0f 11 94 24 ?? "
        "03 00 00 0f 11 8c 24 ?? 03 00 00 0f 11 84 24 ?? 03 00 00 c7 84 24 ?? 03 00 00 00 00 00 00 48 c7 44 24 30 02 00 00 00 "
        "0f 57 c0 0f 11 84 24 ?? 03 00 00 48 c7 44 24 20 00 00 00 00 c6 84 24 ?? 03 00 00 00 48 c7 84 24 ?? 02 00 00 02 00 00 "
        "00 48 8d 05 ?? ?? ?? ?? 48 89 84 24 ?? 03 00 00 48 c7 84 24 ?? 03 00 00 1b"), NULL, 0, NULL},
    [ADD_CHILD] = {"add a child to a box",
        SYSTEM("41 57 41 56 41 54 53 48 83 ec 58 49 89 f6 48 89 fb 4c 8b 3e 48 8b 46 18 48 89 44 24 30 0f 10 46 08 0f 29 44 24 20 31 c9 "
        "4d 85 ff 0f 95 c1 48 8b 47 40",
        "55 41 56 56 57 53 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 ?? fe ff ff ff 48 89 d7 48 89 ce 0f 10 02 0f "
        "10 4a 10 0f 29 45 ?? 0f 29 4d ?? 48 8b 5d ?? 31 c9 48 85 db 0f 95 c1 48 8b 46 40"), NULL, 0, NULL},
    [BOX_USER] = {"an icon or an empty box",
        SYSTEM("55 41 56 53 48 81 ec ?? ?? ?? ?? 89 d5 48 89 fb 48 8b 06 8a 00 2c 1a 0f b6 c8 b8 01 00 00 00 0f 43 c1 84 c0 74 ?? 0f b6 "
        "c0 83 f8 01 75 ?? 48 8d 35 ?? ?? ?? ?? 48 8d 7c 24 08 ff 15 ?? ?? ?? ?? 48 8d 3d ?? ?? ?? ?? ff 15 ?? ?? ?? ?? f3 0f 59 "
        "05 ?? ?? ?? ?? 4c 8d b4 24 90 00 00 00 48 8d 74 24 08 4c 89 f7 ff 15 ?? ?? ?? ?? 48 89 df 4c 89 f6 ff 15 ?? ?? ?? ??",
        "55 56 57 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 85 ?? ?? ?? ?? fe ff ff ff 44 89 c7 48 89 ce 48 8b 02 8a "
        "00 2c 1a 0f b6 c8 b8 01 00 00 00 0f 43 c1 84 c0 74 ?? 0f b6 c0 83 f8 01 75 ?? 48 8d 15 ?? ?? ?? ?? 48 8d 4d ?? e8 ?? "
        "?? ?? ?? c6 85 ?? ?? ?? ?? 01 48 8d 0d ?? ?? ?? ?? e8 ?? ?? ?? ?? 90 f3 0f 59 05 ?? ?? ?? ?? c6 85 ?? ?? ?? ?? 00 48 "
        "8d 4d ?? 48 8d 55 ?? 0f 28 d0 e8 ?? ?? ?? ?? 90 48 8d 55 ?? 48 89 f1 e8 ?? ?? ?? ??"), NULL, 0, NULL},
    [SET_ICON] = {"icon of a node",
        SYSTEM("41 56 53 48 83 ec 58 48 89 f3 48 89 7c 24 08 48 8d 7c 24 08 48 89 7c 24 10 4c 8d 74 24 18 c7 44 24 18 02 00 00 00 0f 10 "
        "06 0f 10 4e 0c 0f 11 44 24 1c 0f 11 4c 24 28 e8 ?? ?? ?? ?? c7 44 24 38 02 00 00 00",
        "55 56 48 81 ec ?? ?? ?? ?? 48 8d ac 24 ?? ?? ?? ?? 48 c7 45 ?? fe ff ff ff 48 89 d6 48 89 4d ?? 48 8d 4d ?? 48 89 4d "
        "?? c7 45 ?? 02 00 00 00 0f 10 02 0f 10 4a 0c 0f 11 45 ?? 0f 11 4d ?? c6 45 ?? 01 e8 ?? ?? ?? ?? 90 c7 45 ?? 02 00 00 "
        "00"), NULL, 0, NULL},
    [NODE_USER] = {"tag of a message",
        SYSTEM("41 56 53 48 83 ec 28 48 89 fb 48 89 7c 24 18 ff 15 ?? ?? ?? ?? 48 89 c7 ff 15 ?? ?? ?? ?? 48 89 c7 ff 15 ?? ?? ?? ?? 49 "
        "89 c6 48 89 44 24 08 48 8d 3d ?? ?? ?? ?? ff 15 ?? ?? ?? ?? f3 0f 58 c0 4c 89 f7 ff 15 ?? ?? ?? ?? 49 89 c6 48 89 44 24 "
        "20 bf 04 00 00 00 ff 15 ?? ?? ?? ?? 4c 89 f7 ff 15 ?? ?? ?? ?? 49 89 c6 48 89 44 24 08 ff 15 ?? ?? ?? ?? f3 0f 11 44 24 "
        "14 48 8d 3d ?? ?? ?? ?? ff 15 ?? ?? ?? ?? f3 0f 10 4c 24 14 f3 0f 59 c8 4c 89 f7 0f 28 c1 ff 15 ?? ?? ?? ?? 48 89 c7 ff "
        "15 ?? ?? ?? ?? 48 89 c7 ff 15 ?? ?? ?? ?? 48 89 c7 48 89 de 48 83 c4 28 5b 41 5e ff 25 ?? ?? ?? ??",
        "55 56 57 48 83 ec ?? 48 8d 6c 24 ?? 0f 29 75 ?? 48 c7 45 ?? fe ff ff ff 48 89 ce 48 89 4d ?? c6 45 ?? 01 e8 ?? ?? ?? "
        "?? 90 c6 45 ?? 01 48 89 c1 e8 ?? ?? ?? ?? 90 c6 45 ?? 01 48 89 c1 e8 ?? ?? ?? ?? 90 48 89 c7 48 89 45 ?? c6 45 ?? 01 "
        "48 8d 0d ?? ?? ?? ?? e8 ?? ?? ?? ?? 90 f3 0f 58 c0 c6 45 ?? 00 48 89 f9 0f 28 c8 e8 ?? ?? ?? ?? 90 48 89 c7 48 89 45 "
        "?? c6 45 ?? 01 b1 04 e8 ?? ?? ?? ?? 90"), NULL, 0, NULL},
};
static void (*new_box)(Box *out, const void *location), (*box_to_element)(Element *out, Box *box);
static Style *(*box_style)(Box *box), *(*node_style)(void **node);
static void *(*new_node)(void), *(*add_node)(void *node, void *child);
static float (*scale_of)(const void *variable); // The zoom of the settings.
static const void *scale;
static const struct { const char *file; size_t len; uint32_t line, column; } location = {"rustcord", 8, 1, 1};

// The status on each device of the people who are online, 2 bits each, in a hash table.
static struct { uint64_t user; int devices; } *people;
static size_t capacity, count;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;

static size_t place_of(uint64_t user) { // Its own, or the free one where it can go.
    size_t i = user * 0x9e3779b97f4a7c15 >> 32;
    while (people[i &= capacity - 1].user && people[i].user != user) i++;
    return i;
}

static void set_devices(uint64_t user, int devices) {
    pthread_mutex_lock(&lock);
    if (count * 2 >= capacity) {
        size_t old = capacity, size = old ? old * 2 : 1024;
        typeof(people) from = people, to = calloc(size, sizeof *to);
        if (!to) { pthread_mutex_unlock(&lock); return; }
        people = to, capacity = size;
        for (size_t i = 0; i < old; i++) if (from[i].user) people[place_of(from[i].user)] = from[i];
        free(from);
    }
    size_t i = place_of(user);
    if (!people[i].user && devices) people[i].user = user, count++;
    people[i].devices = devices;
    pthread_mutex_unlock(&lock);
}

static int devices_of(uint64_t user) {
    pthread_mutex_lock(&lock);
    int devices = capacity ? people[place_of(user)].devices : 0;
    pthread_mutex_unlock(&lock);
    return devices;
}

static void *read_presence(Presence *out, void *reader) {
    ((void *(*)(Presence *, void *))functions[READ_PRESENCE].original)(out, reader);
    uint64_t user = out->has_id == 1 ? out->id : !out->has_id && out->has_user == 1 ? out->user_id : 0;
    int devices = 0;
    if (!user) return out;
    for (int i = 0; i < DEVICES; i++) if (out->devices[i] < 3) devices |= (out->devices[i] + 1) << 2 * i;
    set_devices(user, devices);
    return out;
}

// Two "variation selectors", with 5 bits each.
#define HIDDEN_START "\xf3\xa0\x84"
#define HIDDEN_LEN 8

static void *user_tag(void *out, const User *user, int in_server, unsigned flags) {
    void *(*original)(void *, const User *, int, unsigned) = (void *(*)(void *, const User *, int, unsigned))functions[USER_TAG].original;
    int devices = rustcord_enabled[PLATFORM_VIEWER] ? devices_of(user->id) : 0, hidden = in_server & 1 && flags & 0x580;
    const Tag *old = user->tag;
    Tag tag = {.shown = 1, .badge.capacity = -1, .known = 1};
    char text[64];
    if (!devices) return original(out, user, in_server, flags);
    if (!hidden && old && old->known == 1 && old->text.capacity != (size_t)-1 && old->shown & 0xff) tag = *old;
    if (tag.text.len > sizeof text - HIDDEN_LEN) return original(out, user, in_server, flags);
    if (tag.text.len) memcpy(text, tag.text.at, tag.text.len);
    memcpy(text + tag.text.len, (char[]){HIDDEN_START[0], HIDDEN_START[1], HIDDEN_START[2], 0x80 | devices >> 5,
        HIDDEN_START[0], HIDDEN_START[1], HIDDEN_START[2], 0x80 | (devices & 31)}, HIDDEN_LEN);
    tag.text = (String){0, text, tag.text.len + HIDDEN_LEN};
    return original(out, &(User){.tag = &tag}, 0, 0); // It copies the texts, and reads nothing else.
}

static int hidden_devices(const char *text, size_t len, int *alone) {
    *alone = len == HIDDEN_LEN;
    if (len < HIDDEN_LEN) return 0;
    const char *at = text + len - HIDDEN_LEN;
    return !memcmp(at, HIDDEN_START, 3) && !memcmp(at + 4, HIDDEN_START, 3) ? (at[3] & 31) << 5 | (at[7] & 31) : 0;
}

// Also removes them from the text, since Windows can draw a square for them. Linux does not, and frees an
// Arc<str> with its length, so that one has to stay as it is there.
static int take_devices(Text *text, int *alone) {
    int is_inside = text->kind < 0x18, devices;
    if (text->kind > 0x19) return 0;
    devices = is_inside ? hidden_devices(text->inside, text->kind, alone) : hidden_devices(text->at + (text->kind == 0x19 ? 16 : 0), text->len, alone); // After its counters.
    if (devices && is_inside) text->kind -= HIDDEN_LEN;
    else if (devices && SYSTEM(text->kind == 0x18, 1)) text->len -= HIDDEN_LEN;
    return devices;
}

static int take_user_devices(UserTag *tag, int *alone) {
    int devices = hidden_devices(tag->text.at, tag->text.len, alone);
    if (devices) tag->text.len -= HIDDEN_LEN;
    return devices;
}

static float pixels(float value) { return value * scale_of(scale); }

static Icon icon_of(int device, int status) {
    return (Icon){6, pixels(SIZE), {colors[status - 1]}, icons[device], 0, 1}; // 6 is for pixels.
}

static void set_row(Style *style) {
    style->display = FLEX, style->align = CENTER, style->shrink = (Length){1, 0};
    style->gap[0] = (Length){0, pixels(GAP)};
}

static void *tag_element(Element *out, unsigned char *tag) {
    void (*add)(void *, Element *) = (void (*)(void *, Element *))functions[ADD_CHILD].original;
    Text *text = (Text *)(tag + 0xd8), *drawn = (Text *)(tag + 0x68); // It has it twice.
    int alone, is_same = !memcmp(text, drawn, sizeof *text), devices = take_devices(text, &alone);
    if (is_same) *drawn = *text;
    ((void *(*)(Element *, void *))functions[TAG_ELEMENT].original)(out, tag);
    if (!devices) return out;
    Box row, box;
    Element element;
    if (alone) { // It has to be somewhere to be freed.
        new_box(&box, &location);
        box_style(&box)->display = HIDDEN;
        add(box.children, out);
        box_to_element(out, &box);
    }
    new_box(&row, &location);
    set_row(box_style(&row));
    add(row.children, out);
    for (int i = 0; i < DEVICES; i++) {
        int status = devices >> 2 * i & 3;
        if (!status) continue;
        ((void (*)(Element *, IconElement *, const void *))functions[NEW_ICON].original)(&element, &(IconElement){.kind = 2, .icon = icon_of(i, status)}, &location);
        add(row.children, &element);
    }
    box_to_element(out, &row);
    return out;
}

static void *with_icons(void *node, int devices, int alone) {
    if (!devices) return node;
    void *(*set_icon)(void *, const Icon *) = (void *(*)(void *, const Icon *))functions[SET_ICON].original;
    void *row = new_node();
    if (alone) node_style(&node)->display = HIDDEN; // It has to be somewhere to be freed.
    set_row(node_style(&row));
    row = add_node(row, node);
    for (int i = 0; i < DEVICES; i++) {
        int status = devices >> 2 * i & 3;
        if (!status) continue;
        Icon icon = icon_of(i, status);
        row = add_node(row, set_icon(new_node(), &icon));
    }
    return row;
}

static void *tag_node(Text *tag, uint64_t server, void *theme, int a, int b, int c, void *look) {
    int alone, devices = take_devices(tag, &alone);
    void *(*original)(Text *, uint64_t, void *, int, int, int, void *) = (void *(*)(Text *, uint64_t, void *, int, int, int, void *))functions[TAG_NODE].original;
    return with_icons(original(tag, server, theme, a, b, c, look), devices, alone);
}

static void *small_tag_node(int function, Text *tag, int hovered, void *theme) {
    int alone, devices = take_devices(tag, &alone);
    return with_icons(((void *(*)(Text *, int, void *))functions[function].original)(tag, hovered, theme), devices, alone);
}

static void *card_tag_node(Text *tag, int hovered, void *theme) { return small_tag_node(CARD_TAG_NODE, tag, hovered, theme); }
static void *member_tag_node(Text *tag, int hovered, void *theme) { return small_tag_node(MEMBER_TAG_NODE, tag, hovered, theme); }
static void *friend_tag_node(Text *tag, int hovered, void *theme) { return small_tag_node(FRIEND_TAG_NODE, tag, hovered, theme); }
static void *other_tag_node(Text *tag, int hovered, void *theme) { return small_tag_node(OTHER_TAG_NODE, tag, hovered, theme); }

static void *tag_button(int function, const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme) {
    UserTag shown = *tag;
    int alone, devices = take_user_devices(&shown, &alone);
    void *(*original)(const void *, size_t, const UserTag *, int, void *, void *) = (void *(*)(const void *, size_t, const UserTag *, int, void *, void *))functions[function].original;
    return with_icons(original(id, id_len, &shown, style, click, theme), devices, alone);
}

static void *editor_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme) {
    return tag_button(EDITOR_TAG_NODE, id, id_len, tag, style, click, theme);
}
static void *profile_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme) {
    return tag_button(PROFILE_TAG_NODE, id, id_len, tag, style, click, theme);
}
static void *embed_tag_node(const void *id, size_t id_len, const UserTag *tag, int style, void *click, void *theme) {
    return tag_button(EMBED_TAG_NODE, id, id_len, tag, style, click, theme);
}

static void *answered_tag_node(const UserTag *tag, int style, void *a, void *theme, int b, int c, float opacity) { // No icons in this small line.
    UserTag shown = *tag;
    int alone, devices = take_user_devices(&shown, &alone);
    void *(*original)(const UserTag *, int, void *, void *, int, int, float) = (void *(*)(const UserTag *, int, void *, void *, int, int, float))functions[ANSWERED_TAG_NODE].original;
    void *node = original(&shown, style, a, theme, b, c, opacity);
    if (devices && alone) node_style(&node)->display = HIDDEN;
    return node;
}

void rustcord_start_platform_viewer(void) {
    const char *plugin = "PlatformViewer";
    if (rustcord_find(plugin, functions, FUNCTIONS)) return;
    const Function size = {.original = rustcord_called(&functions[BOX_USER], SYSTEM(0x65, 0x7f))}, flex = {.original = rustcord_called(&functions[NODE_USER], SYSTEM(0x9f, 0xd2))};
    new_box = rustcord_called(&functions[BOX_USER], SYSTEM(0x3a, 0x4c));
    box_to_element = rustcord_called(&functions[BOX_USER], SYSTEM(0x71, 0x8c));
    box_style = rustcord_called(&size, SYSTEM(0x13, 0x25));
    new_node = rustcord_called(&functions[NODE_USER], SYSTEM(0xf, 0x23));
    scale = rustcord_called(&functions[NODE_USER], SYSTEM(0x2f, 0x4e));
    scale_of = rustcord_called(&functions[NODE_USER], SYSTEM(0x36, 0x55));
    add_node = rustcord_called(&functions[NODE_USER], SYSTEM(0xbb, 0xef));
    node_style = rustcord_called(&flex, SYSTEM(0x10, 0x1c));
    for (int i = 0; i < DEVICES; i++) if ((icons[i] = rustcord_icon(names[i])) == NO_ICON) { rustcord_missing(plugin, names[i]); return; }
    if (new_box && box_to_element && box_style && new_node && scale && scale_of && add_node && node_style) rustcord_replace(functions, FUNCTIONS);
    else rustcord_missing(plugin, "boxes and nodes");
}
