#include "../plugins/badges.c"
#include <assert.h>
#include <unistd.h>

static char path[64];
static int downloads;
void rustcord_path(char out[4096], const char *name) { assert(!strcmp(name, "badges.json")); strcpy(out, path); }
void rustcord_run(const char *command, const char *argument) { assert(strstr(command, FOLDER "badges.json") && !strcmp(argument, path)); downloads++; }
void rustcord_hook(const char *plugin, Function *list, int count) { (void)plugin, (void)list, (void)count; }

static char got[4096];
static int reads, fails;
static void *fake_read(void *out, const Reader *reader) {
    assert(reader->json.at == reader->text.at && reader->json.len == reader->text.len && !reader->position[0] && !reader->position[1]);
    snprintf(got, sizeof got, "%.*s", (int)reader->json.len, reader->json.at);
    *(int *)out = fails && !reads ? 2 : 1;
    reads++;
    return out;
}
static void expect(const char *json, const char *expected) {
    size_t len = strlen(json);
    int out = 0;
    char *exact = malloc(len + !len); // Not terminated: reading past the end is an error.
    memcpy(exact, json, len);
    reads = 0;
    assert(read_profile(&out, &(Reader){{exact, len}, {0}, {exact, len}}) == &out && out == 1);
    free(exact);
    if (!strcmp(got, expected)) return;
    fprintf(stderr, "expected %s\n     got %s\n", expected, got);
    abort();
}
static void write_list(const char *text) {
    FILE *file = fopen(path, "w");
    fputs(text, file);
    fclose(file);
}

// Discord's side: each picture is a new address, and one of the two is chosen.
static uint64_t made;
static unsigned char moved;
static const uint64_t *chosen, *dropped;
static void *fake_picture(uint64_t *out, Picture *picture, const void *other, int option, float width, float height) {
    assert(!other && option == 3 && width == 20 && height == 22);
    moved = picture->moves;
    out[0] = 4, out[1] = made += 16;
    return out;
}
static void *fake_choice(void *out, int when, const uint64_t *hdr, const uint64_t *normal) { chosen = when ? hdr : normal, dropped = when ? normal : hdr; return out; }
static int moves(const char *url, int shared) {
    size_t len = strlen(url);
    char *text = malloc(16 + len), *at = shared ? text : text + 16;
    memcpy(text + 16, url, len);
    uint64_t hdr[4] = {0}, normal[4] = {1};
    int out;
    Picture picture = {.kind = shared ? 0x19 : 0x18, .at = at, .len = len};
    assert(new_picture(hdr, &picture, NULL, 3, 20, 22) == hdr);
    assert(choose_picture(&out, 0, hdr, normal) == &out);
    int result = moved;
    assert(chosen == (result ? hdr : normal) && dropped == (result ? normal : hdr));
    choose_picture(&out, 1, hdr, normal); // On an HDR screen.
    assert(chosen == hdr && dropped == normal);
    hdr[1]++; // Another picture.
    choose_picture(&out, 0, hdr, normal);
    assert(chosen == normal);
    free(text);
    return result;
}

// Discord's side: the variant is a part of the address.
static void *fake_address(String *out, const void *hosts, uint64_t number, int moves, const char *variant, size_t len) {
    assert(!hosts);
    out->at = malloc(out->capacity = 200 + len);
    out->len = sprintf(out->at, "https://cdn/shop/%" PRIu64 "/%.*s%s%s", number, (int)len, variant ? variant : "", len ? "/" : "", moves ? "animated" : "static");
    return out;
}
static void address(uint64_t number, int moves, const char *variant, const char *expected) {
    String out;
    assert(decoration_address(&out, NULL, number, moves, variant, variant ? strlen(variant) : 0) == &out);
    if (out.len != strlen(expected) || memcmp(out.at, expected, out.len)) { fprintf(stderr, "expected %s\n     got %.*s\n", expected, (int)out.len, out.at); abort(); }
    free(out.at);
}

#define USER(id) "{\"user\":{\"bio\":\"\",\"id\":\"" id "\"},\"badges\":"
#define CAKE "{\"id\":\"rustcord-cake\",\"icon\":\"rustcord-cake\",\"description\":\"A \\\"cake\\\"\",\"icon_src\":\"" FOLDER "cake.png#rustcord\"}"
#define BOSS "{\"id\":\"rustcord-boss\",\"icon\":\"rustcord-boss\",\"description\":\"Boss\",\"icon_src\":\"https://a.b/c.png#rustcord\",\"link\":\"https://a.b\"}"

int main(void) {
    strcpy(path, "/tmp/rustcord-test-XXXXXX");
    close(mkstemp(path));
    function.original = fake_read;
    rustcord_start_badges();
    assert(downloads == 1);
    expect(USER("7") "[]}", USER("7") "[]}"); // The list is empty.

    write_list("{\"badges\": {\"cake\": {\"text\": \"A \\\"cake\\\"\", \"image\": \"cake.png\"}, \"boss\": {\"link\": \"https://a.b\", \"image\": \"https://a.b/c.png\", \"text\": \"Boss\"}, \"bad\": {\"text\": 5}},\n"
               "\"users\": {\"7\": [\"boss\", \"cake\"], \"8\": [\"cake\", \"unknown\", \"bad\", 4], \"9\": [], \"10\": \"cake\"}}");
    expect(USER("7") "[]}", USER("7") "[" BOSS "," CAKE "]}");
    expect(USER("7") "[ {\"id\":\"premium\"}],\"x\":[]}", USER("7") "[" BOSS "," CAKE ",{\"id\":\"premium\"}],\"x\":[]}");
    expect(USER("8") "[ ]}", USER("8") "[" CAKE "]}");
    const char *const same[] = {"", "{", "[]", USER("9") "[]}", USER("1") "[]}", USER("77") "[]}", USER("7") "null}", USER("7") "[", USER("7") "[" CAKE "]}", "{\"badges\":[]}", "{\"badges\":[],\"user\":{\"id\":7}}"};
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) expect(same[i], same[i]);

    // If Discord cannot read the new profile, it gets the one that it received.
    fails = 1;
    expect(USER("7") "[]}", USER("7") "[]}");
    assert(reads == 2);
    fails = 0;

    const struct { const char *list, *names; } groups[] = {
        {"[\"Al\"]", "Al"}, {"[\"Al\", \"D\u00e9d\u00e9\" , 5, \"C, d\"]", "Al, D\u00e9d\u00e9, C, d"}, {"[]", NULL}, {"\"Al\"", NULL}, {"5", NULL}, {"[\"Al", NULL},
    };
    for (size_t i = 0; i < sizeof groups / sizeof *groups; i++) {
        char list[128], *names;
        snprintf(list, sizeof list, "{\"top supporters\": [\"Top\"], \"supporters\": %s}", groups[i].list);
        write_list(list);
        names = rustcord_supporters("supporters");
        assert(!names == !groups[i].names && (!names || !strcmp(names, groups[i].names)));
        free(names);
    }
    assert(!rustcord_supporters("others"));
    write_list("{\"badges\": {\"cake\": {\"text\": \"A \\\"cake\\\"\", \"image\": \"cake.png\"}, \"boss\": {\"link\": \"https://a.b\", \"image\": \"https://a.b/c.png\", \"text\": \"Boss\"}}, \"users\": {\"7\": [\"boss\", \"cake\"]}}");

    // An old list, then broken ones.
    assert(downloads == 1);
    refreshed -= 1000;
    expect(USER("7") "[]}", USER("7") "[" BOSS "," CAKE "]}");
    expect(USER("7") "[]}", USER("7") "[" BOSS "," CAKE "]}");
    assert(downloads == 2);
    const char *const broken[] = {"{", "[]", "{\"users\":{\"7\":[\"cake\"]}}", "{\"users\":{\"7\":[\"cake", "{\"users\":{\"7\":[\"\"]},\"badges\":{}}", "<html>"};
    for (size_t i = 0; i < sizeof broken / sizeof *broken; i++) write_list(broken[i]), expect(USER("7") "[]}", USER("7") "[]}");
    unlink(path);
    expect(USER("7") "[]}", USER("7") "[]}");
    assert(!rustcord_supporters("supporters"));

    // Decorations: "gear" is 0x67656172.
    #define GEAR "{\"asset\":\"rustcord\",\"sku_id\":\"1734697330\",\"expires_at\":null}"
    #define WITH(value, badges) "{\"badges\":[" badges "],\"user\":{\"id\":\"7\",\"avatar_decoration_data\":" value ",\"x\":1},\"y\":[2]}"
    const char *decorations = "{\"badges\": {\"cake\": {\"text\": \"A \\\"cake\\\"\", \"image\": \"cake.png\"}}, \"users\": {\"6\": [\"cake\"]},"
        "\"decorations\": {\"7\": \"gear\", \"6\": \"gear\", \"5\": \"too-long-\", \"4\": \"../x\", \"3\": \"\", \"2\": 5}}";
    write_list(decorations);
    expect(WITH("null", ""), WITH("null", "")); // The function that makes the addresses is missing.
    decoration.original = fake_address;
    expect(WITH("null", ""), WITH(GEAR, ""));
    expect(WITH("{\"asset\":\"a\",\"sku_id\":\"1\"}", ""), WITH(GEAR, ""));
    expect(WITH(GEAR, ""), WITH(GEAR, ""));
    expect("{\"user\": {\"id\":\"6\"},\"badges\":[]}", "{\"user\": {\"avatar_decoration_data\":" GEAR ",\"id\":\"6\"},\"badges\":[" CAKE "]}");
    const char *const plain[] = {USER("5") "[]}", USER("4") "[]}", USER("3") "[]}", USER("2") "[]}", USER("1") "[]}", "{\"user\":{\"id\":7}}"};
    for (size_t i = 0; i < sizeof plain / sizeof *plain; i++) expect(plain[i], plain[i]);
    fails = 1;
    expect(WITH("null", ""), WITH("null", ""));
    fails = 0;
    unlink(path);
    expect(WITH("null", ""), WITH("null", ""));

    address(0x67656172, 0, NULL, FOLDER "decorations/gear.png");
    address(0x67656172, 1, "wide", FOLDER "decorations/gear.webp");
    address(0x612d62303979787aULL, 0x101, NULL, FOLDER "decorations/a-b09yxz.webp");
    address(1440445626939736400ULL, 1, NULL, "https://cdn/shop/1440445626939736400/animated");
    address(1440445626939736400ULL, 0, "wide", "https://cdn/shop/1440445626939736400/wide/static");
    address(0, 0, NULL, "https://cdn/shop/0/static");
    address(0x67006172, 0, NULL, "https://cdn/shop/1728078194/static");

    pictures[NEW_PICTURE].original = fake_picture, pictures[CHOOSE_PICTURE].original = fake_choice;
    for (int shared = 0; shared < 2; shared++) {
        assert(moves("https://a.b/c.png#rustcord", shared) && moves("x#rustcord", shared));
        assert(!moves("https://a.b/c.png", shared) && !moves("#rustcord", shared) && !moves("", shared) && !moves("https://a.b/#rustcord.png", shared));
    }
    puts("TEST_BADGES_OK");
}
