#include "../plugins/custom-css.c"
#include <assert.h>
#include <unistd.h>

int rustcord_enabled[PLUGINS] = {[CUSTOM_CSS] = 1};
static char path[64], themes[] = "x{\"text-default\": \"#11223344\",\"text-default-2\": \"#11223344\",\"brand\": \"#0a0b0c0d\",\"short\": \"#fff\"}"
                                 "{\"text-default\": \"#55667788\"}";
void rustcord_path(char out[4096], const char *name) { assert(!strcmp(name, "quick.css")); strcpy(out, path); }
void *rustcord_search(const void *previous, const void *bytes, size_t len) {
    const char *from = previous ? (const char *)previous + 1 : themes;
    return memmem(from, themes + sizeof themes - from, bytes, len);
}
void rustcord_write(void *at, const void *bytes, size_t len) { memcpy(at, bytes, len); }

static const char *read_color(const char *text) {
    static char out[9];
    char css[256];
    Variable variables[8];
    snprintf(css, sizeof css, ":root { --blue: #00f; --loop: var(--loop); --x: %s }", text);
    size_t count = parse(css, variables, 8);
    assert(count == 3);
    return color(variables, count, variables[2].value, 0, out) ? out : "none";
}

int main(void) {
    const char *const colors[][2] = {
        {"#abc", "aabbccff"}, {"#abcd", "aabbccdd"}, {"#123456", "123456ff"}, {"#12345678", "12345678"}, {"#12345", "none"},
        {"rgb(255, 0, 128)", "ff0080ff"}, {"rgba(255,0,128,.5)", "ff008080"}, {"rgb(255 0 128 / 50%)", "ff008080"}, {"rgb(100% 0% 999)", "ff00ffff"},
        {"hsl(0, 100%, 50%)", "ff0000ff"}, {"hsl(120deg 100% 25% / 0)", "00800000"}, {"hsl(-120, 100%, 50%)", "0000ffff"}, {"hsl(77, 0%, 100%)", "ffffffff"},
        {"var(--blue)", "0000ffff"}, {"var(--none, #fff)", "ffffffff"}, {"var(--none, var(--blue))", "0000ffff"}, {"var(--none)", "none"}, {"var(--loop)", "none"},
        {"red", "none"}, {"rgb(", "none"}, {"rgb(1, 2)", "none"}, {"url(x)", "none"}, {"", "none"},
    };
    for (size_t i = 0; i < sizeof colors / sizeof *colors; i++) {
        if (!strcmp(read_color(colors[i][0]), colors[i][1])) continue;
        fprintf(stderr, "%s gave %s\n", colors[i][0], read_color(colors[i][0]));
        return 1;
    }

    // Comments are ignored, the last value wins and other names stay.
    strcpy(path, "/tmp/rustcord-test-XXXXXX");
    int file = mkstemp(path);
    const char css[] = "/* --brand: #fff; */ .a { color: var(--brand); --text-default: #000; }\n:root{--text-default:#abcdef}/*";
    assert(file >= 0 && write(file, css, sizeof css - 1) == sizeof css - 1);
    close(file);
    rustcord_enabled[CUSTOM_CSS] = 0;
    rustcord_start_custom_css();
    assert(!strstr(themes, "abcdef"));
    rustcord_enabled[CUSTOM_CSS] = 1;
    rustcord_start_custom_css();
    assert(!strcmp(themes, "x{\"text-default\": \"#abcdefff\",\"text-default-2\": \"#11223344\",\"brand\": \"#0a0b0c0d\",\"short\": \"#fff\"}"
                           "{\"text-default\": \"#abcdefff\"}"));
    unlink(path);
    rustcord_start_custom_css(); // No file.
    puts("TEST_CUSTOM_CSS_OK");
}
