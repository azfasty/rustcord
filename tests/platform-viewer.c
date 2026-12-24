#include "../plugins/platform-viewer.c"
#include <assert.h>
#include <stdio.h>

int rustcord_enabled[PLUGINS];
static int replaced, missing, not_found;
int rustcord_find(const char *plugin, Function *list, int len) { (void)plugin; assert(list == functions && len == FUNCTIONS); return not_found; }
void rustcord_replace(Function *list, int len) { assert(list == functions && len == FUNCTIONS); replaced++; }
void rustcord_missing(const char *plugin, const char *name) { (void)plugin, (void)name; missing++; }
static void *called = &called;
static const char *no_icon = "";
int rustcord_icon(const char *name) {
    static const struct { const char *name; int number; } all[] = {{"Screen", 0x220}, {"MobilePhone", 0x19d}, {"GlobeEarth", 0x141}, {"GameController", 0x13e}, {"VrHeadset", 0x2b4}};
    int i = 0;
    while (strcmp(all[i].name, name)) assert(++i < 5);
    return strcmp(name, no_icon) ? all[i].number : NO_ICON;
}
void *rustcord_called(const Function *function, size_t offset) { (void)function, (void)offset; return called; }

// The JSON reader: what Phoenix read is given instead of the JSON.
static void *fake_read(Presence *out, void *reader) { *out = *(Presence *)reader; return out; }
static void presence(uint64_t has_id, uint64_t id, uint64_t has_user, uint64_t user, const char devices[DEVICES]) {
    Presence in = {.has_id = has_id, .id = id, .has_user = has_user, .user_id = user}, out;
    memcpy(in.devices, devices, DEVICES);
    assert(read_presence(&out, &in) == &out && !memcmp(&in, &out, sizeof in));
}

// The tag of a user: this keeps what Discord would copy.
static char got[128];
static const User *asked;
static uint64_t server;
static void *fake_user_tag(void *out, const User *user, int in_server, unsigned flags) {
    asked = in_server || flags ? user : NULL;
    if (user->tag) snprintf(got, sizeof got, "%.*s", (int)user->tag->text.len, user->tag->text.at), server = user->tag->server;
    else strcpy(got, "none");
    assert(!user->tag || (user->tag->known == 1 && user->tag->shown & 1));
    return out;
}
static const char *tag_of(uint64_t id, const Tag *tag, int in_server, unsigned flags) {
    int out;
    User user = {.id = id, .tag = tag};
    assert(user_tag(&out, &user, in_server, flags) == &out);
    return got;
}

// Discord's side of drawing: nodes and elements are both a list of children.
typedef struct Node { Style style; Icon icon; int children, is_tag; struct Node *child[8]; } Node;
static Node nodes[64];
static int used;
static void *fake_node(void) { assert(used < 64); return &nodes[used++]; }
static void *fake_add(void *node, void *child) { Node *n = node; assert(n->children < 8); n->child[n->children++] = child; return n; }
static Style *fake_style(void **node) { return &((Node *)*node)->style; }
static void *fake_icon(void *node, const Icon *icon) { ((Node *)node)->icon = *icon; return node; }
static float fake_scale(const void *variable) { assert(variable == &called); return 1.5; }
static Node *fake_tag(void) { Node *node = fake_node(); node->is_tag = 1; return node; }
static size_t shown; // The length of the text that Discord draws.
static size_t len_of(const Text *text) { return text->kind < 0x18 ? text->kind : text->len; }
static void *fake_tag_node(Text *tag, uint64_t id, void *theme, int a, int b, int c, void *look) {
    shown = len_of(tag);
    assert(id == 1 && theme == &server && a == 2 && b == 3 && c == 4 && look == &used);
    return fake_tag();
}
static void *fake_small(Text *tag, int hovered, void *theme) { shown = len_of(tag); assert(hovered == 1 && theme == &server); return fake_tag(); }
static void *fake_button(const void *id, size_t len, const UserTag *tag, int style, void *click, void *theme) {
    shown = tag->text.len;
    assert(id == &nodes && len == 5 && tag->server == 9 && style == 6 && click == &used && theme == &server);
    return fake_tag();
}
static void *fake_answered(const UserTag *tag, int style, void *a, void *theme, int b, int c, float opacity) {
    shown = tag->text.len;
    assert(tag->server == 9 && style == 1 && a == &used && theme == &server && b == 2 && c == 3 && opacity == 0.5);
    return fake_tag();
}
static void fake_box(Box *out, const void *at) { assert(at == &location); memset(out, 0, sizeof *out); out->words[0] = out->children[0] = (uint64_t)fake_node(); }
static Style *fake_box_style(Box *box) { return &((Node *)box->words[0])->style; }
static void fake_box_to_element(Element *out, Box *box) { out->words[0] = box->words[0]; }
static void fake_add_child(void *children, Element *child) { fake_add((void *)*(uint64_t *)children, (void *)child->words[0]); }
static void *fake_tag_element(Element *out, unsigned char *tag) { shown = len_of((Text *)(tag + 0xd8)); out->words[0] = (uint64_t)fake_tag(); return out; }
static void fake_new_icon(Element *out, IconElement *icon, const void *at) {
    assert(at == &location && icon->kind == 2);
    Node *node = fake_node();
    node->icon = icon->icon, out->words[0] = (uint64_t)node;
}

// A row with the tag, then a phone that is online and a browser on do not disturb.
static void check_row(const Node *row, int alone, int in_box) {
    assert(row->children == 3 && row->style.display == FLEX && row->style.align == CENTER && row->style.gap[0].value == 3 && row->style.shrink.unit == 1 && !row->style.shrink.value);
    const Node *tag = row->child[0], *phone = row->child[1], *browser = row->child[2];
    if (alone && in_box) assert(!tag->is_tag && tag->style.display == HIDDEN && tag->children == 1 && tag->child[0]->is_tag);
    else assert(tag->is_tag && tag->style.display == (alone ? HIDDEN : 0));
    assert(phone->icon.icon == 0x19d && phone->icon.colors[0] == 0x45a366ff && phone->icon.size == 21 && phone->icon.unit == 6 && phone->icon.has_colors);
    assert(browser->icon.icon == 0x141 && browser->icon.colors[0] == 0xd83a42ff);
    used = 0;
    memset(nodes, 0, sizeof nodes);
}
static Text text_of(const char *text, size_t len, int kind) { // Inside, static, or shared with its counters before.
    static char shared[128];
    Text out = {.kind = kind ? kind : (int)len};
    memcpy(shared + 16, text, len);
    if (!kind) memcpy(out.inside, text, len);
    else out.at = kind == 0x19 ? shared : shared + 16, out.len = len;
    return out;
}

#define NONE "\xff\xff\xff\xff\xff"
#define PHONE_AND_BROWSER "\xf3\xa0\x84\x81\xf3\xa0\x84\x94" // 1 << 2 | 3 << 4 is 1 and 20 in 5 bits each.

int main(void) {
    functions[READ_PRESENCE].original = fake_read, functions[USER_TAG].original = fake_user_tag;
    assert(!devices_of(7)); // Nobody yet.

    // The id is alone in the first list of friends, and in a user in what follows.
    presence(1, 7, 2, 0, "\xff\0\2\xff\xff");
    assert(devices_of(7) == (1 << 2 | 3 << 4));
    presence(0, 99, 1, 8, "\1\xff\xff\0\2");
    assert(devices_of(8) == (2 | 1 << 6 | 3 << 8) && !devices_of(99));
    presence(0, 99, 1, 7, "\0\xff\xff\xff\xff");
    assert(devices_of(7) == 1);
    presence(2, 7, 1, 7, "\2\2\2\2\2"), presence(0, 7, 2, 7, "\2\2\2\2\2"), presence(0, 7, 0, 7, "\2\2\2\2\2"), presence(1, 0, 1, 7, "\2\2\2\2\2"); // Errors, and nobody.
    assert(devices_of(7) == 1);
    presence(1, 7, 2, 0, "\4\3\xff\xff\xff"); // Offline.
    assert(!devices_of(7));
    presence(1, 12345, 2, 0, NONE);
    assert(count == 2); // People who are offline take no place.
    for (uint64_t id = 1000; id < 6000; id++) presence(0, 0, 1, id << 22, (char[]){id % 3, -1, -1, -1, -1});
    for (uint64_t id = 1000; id < 6000; id++) assert(devices_of(id << 22) == (int)(id % 3) + 1);
    assert(devices_of(8) == (2 | 1 << 6 | 3 << 8) && !devices_of(999ULL << 22) && count == 5002);

    // The tag of a user carries their devices, and stays as it is without them.
    presence(1, 7, 2, 0, "\xff\0\2\xff\xff");
    Tag tag = {.shown = 1, .server = 5, .text = {4, "TEST", 4}, .badge = {-1, NULL, 0}, .known = 1};
    assert(!strcmp(tag_of(7, &tag, 1, 1), "TEST") && asked); // The plugin is off.
    rustcord_enabled[PLATFORM_VIEWER] = 1;
    assert(!strcmp(tag_of(7, &tag, 1, 1), "TEST" PHONE_AND_BROWSER) && !asked && server == 5);
    assert(!strcmp(tag_of(7, NULL, 1, 1), PHONE_AND_BROWSER));
    assert(!strcmp(tag_of(6, &tag, 1, 1), "TEST") && asked);
    assert(!strcmp(tag_of(6, NULL, 1, 1), "none") && asked);
    assert(!strcmp(tag_of(7, &tag, 1, 0x80), PHONE_AND_BROWSER)); // Where Discord hides the tag.
    assert(!strcmp(tag_of(7, &tag, 0, 0x80), "TEST" PHONE_AND_BROWSER));
    Tag other = tag;
    other.shown = 0;
    assert(!strcmp(tag_of(7, &other, 1, 1), PHONE_AND_BROWSER));
    other = tag, other.known = 0;
    assert(!strcmp(tag_of(7, &other, 1, 1), PHONE_AND_BROWSER));
    other = tag, other.text.capacity = -1, other.text.at = NULL;
    assert(!strcmp(tag_of(7, &other, 1, 1), PHONE_AND_BROWSER));
    char longest[57];
    memset(longest, 'a', 57);
    other = tag, other.text = (String){0, longest, 56};
    assert(strlen(tag_of(7, &other, 1, 1)) == 64);
    other.text.len = 57;
    assert(strlen(tag_of(7, &other, 1, 1)) == 57 && asked); // Too long: unchanged.

    // Reading them back, from each kind of text.
    int alone;
    const char *const with = "TEST" PHONE_AND_BROWSER;
    for (int kind = 0; kind < 0x1a; kind += kind ? 1 : 0x18) {
        assert(take_devices(&(Text[]){text_of(with, 12, kind)}[0], &alone) == 0x34 && !alone);
        assert(take_devices(&(Text[]){text_of(with + 4, 8, kind)}[0], &alone) == 0x34 && alone);
        assert(!take_devices(&(Text[]){text_of("TEST", 4, kind)}[0], &alone) && !alone);
        assert(!take_devices(&(Text[]){text_of("", 0, kind)}[0], &alone) && !alone);
        assert(!take_devices(&(Text[]){text_of("ABCDEFGH", 8, kind)}[0], &alone));
        assert(!take_devices(&(Text[]){text_of("ABCD\xf3\xa0\x84\x81", 8, kind)}[0], &alone));
        Text text = text_of(with, 12, kind); // It no longer has them, except in a text that others use.
        take_devices(&text, &alone);
        assert(len_of(&text) == (kind == 0x19 ? 12 : 4));
    }
    assert(!take_devices(&(Text){.kind = 0x1a}, &alone));

    // It only starts with everything it needs.
    not_found = 1, rustcord_start_platform_viewer(), assert(!replaced && !missing);
    not_found = 0, called = NULL, rustcord_start_platform_viewer(), assert(!replaced && missing == 1);
    called = &called, no_icon = "VrHeadset", rustcord_start_platform_viewer(), assert(!replaced && missing == 2);
    no_icon = "", rustcord_start_platform_viewer(), assert(replaced == 1 && missing == 2 && icons[HEADSET] == 0x2b4);

    // Drawing, with nodes then with elements.
    new_node = fake_node, add_node = fake_add, node_style = fake_style, scale_of = fake_scale, scale = &called;
    functions[SET_ICON].original = fake_icon, functions[TAG_NODE].original = fake_tag_node, functions[ANSWERED_TAG_NODE].original = fake_answered;
    void *(*const small[])(Text *, int, void *) = {card_tag_node, member_tag_node, friend_tag_node, other_tag_node};
    void *(*const buttons[])(const void *, size_t, const UserTag *, int, void *, void *) = {editor_tag_node, profile_tag_node, embed_tag_node};
    for (int i = 0; i < 4; i++) functions[CARD_TAG_NODE + i].original = fake_small;
    for (int i = 0; i < 3; i++) functions[EDITOR_TAG_NODE + i].original = fake_button;
    for (int hidden = 0; hidden < 2; hidden++) {
        const char *at = with + 4 * hidden;
        size_t len = 12 - 4 * hidden;
        const size_t visible = len - 8;
        const UserTag tag = {.text = {len, at, len}, .server = 9};
        check_row(tag_node(&(Text[]){text_of(at, len, 0)}[0], 1, &server, 2, 3, 4, &used), hidden, 0);
        assert(shown == visible);
        for (int i = 0; i < 4; i++) check_row(small[i](&(Text[]){text_of(at, len, 0)}[0], 1, &server), hidden, 0), assert(shown == visible);
        for (int i = 0; i < 3; i++) check_row(buttons[i](nodes, 5, &tag, 6, &used, &server), hidden, 0), assert(shown == visible);
        Node *answered = answered_tag_node(&tag, 1, &used, &server, 2, 3, 0.5);
        assert(shown == visible && tag.text.len == len);
        assert(answered->is_tag && answered->style.display == (hidden ? HIDDEN : 0));
        used = 0, memset(nodes, 0, sizeof nodes);
    }
    Text plain = text_of("TEST", 4, 0);
    Node *node = tag_node(&plain, 1, &server, 2, 3, 4, &used);
    assert(node->is_tag && used == 1 && !node->style.display);

    new_box = fake_box, box_style = fake_box_style, box_to_element = fake_box_to_element;
    functions[TAG_ELEMENT].original = fake_tag_element, functions[NEW_ICON].original = fake_new_icon, functions[ADD_CHILD].original = fake_add_child;
    uint64_t whole[0x20] = {0};
    Element element;
    for (int hidden = 0; hidden < 2; hidden++) {
        used = 0, memset(nodes, 0, sizeof nodes);
        *(Text *)&whole[0x68 / 8] = *(Text *)&whole[0xd8 / 8] = text_of(with + 4 * hidden, 12 - 4 * hidden, 0x18);
        assert(tag_element(&element, (unsigned char *)whole) == &element);
        check_row((Node *)element.words[0], hidden, 1);
        assert(shown == (hidden ? 0 : 4) && len_of((Text *)&whole[0x68 / 8]) == shown);
    }
    *(Text *)&whole[0xd8 / 8] = plain;
    tag_element(&element, (unsigned char *)whole);
    assert(((Node *)element.words[0])->is_tag && used == 1);
    puts("TEST_PLATFORM_VIEWER_OK");
}
