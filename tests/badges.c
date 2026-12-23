#include "../plugins/badges.c"
#include <assert.h>
#include <unistd.h>

int rustcord_enabled[PLUGINS] = {[BADGES] = 1};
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

#define USER(id) "{\"user\":{\"bio\":\"\",\"id\":\"" id "\"},\"badges\":"
#define CAKE "{\"id\":\"rustcord-cake\",\"icon\":\"rustcord-cake\",\"description\":\"A \\\"cake\\\"\",\"icon_src\":\"" FOLDER "cake.png\"}"
#define BOSS "{\"id\":\"rustcord-boss\",\"icon\":\"rustcord-boss\",\"description\":\"Boss\",\"icon_src\":\"https://a.b/c.png\",\"link\":\"https://a.b\"}"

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

    // Turned off, then an old list, then broken ones.
    rustcord_enabled[BADGES] = 0;
    refreshed -= 1000;
    expect(USER("7") "[]}", USER("7") "[]}");
    assert(downloads == 1);
    rustcord_enabled[BADGES] = 1;
    expect(USER("7") "[]}", USER("7") "[" BOSS "," CAKE "]}");
    expect(USER("7") "[]}", USER("7") "[" BOSS "," CAKE "]}");
    assert(downloads == 2);
    const char *const broken[] = {"{", "[]", "{\"users\":{\"7\":[\"cake\"]}}", "{\"users\":{\"7\":[\"cake", "{\"users\":{\"7\":[\"\"]},\"badges\":{}}", "<html>"};
    for (size_t i = 0; i < sizeof broken / sizeof *broken; i++) write_list(broken[i]), expect(USER("7") "[]}", USER("7") "[]}");
    unlink(path);
    expect(USER("7") "[]}", USER("7") "[]}");
    puts("TEST_BADGES_OK");
}
