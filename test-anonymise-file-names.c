#include "plugins/anonymise-file-names.c"
#include <assert.h>

int rustcord_enabled[PLUGINS];
int rustcord_hook(Function *list, int count) { (void)list, (void)count; return 1; }
static void *fake_write(char *file, void *out) { return file == out ? file : NULL; }

// Sends a file and checks that only these bytes changed.
static void expect(const char *text, size_t start, size_t end) {
    char name[64], file[0x28 + sizeof(String)] = {0};
    size_t len = strlen(text);
    memcpy(name, text, len);
    memcpy(file + 0x28, &(String){len, name, len}, sizeof(String));
    assert(write_file(file, file) == file);
    assert(!memcmp(name, text, start) && !memcmp(name + end, text + end, len - end));
    for (size_t i = start; i < end; i++) assert(name[i] >= 'a' && name[i] <= 'z');
}

int main(void) {
    function.original = fake_write;
    expect("ME.png", 0, 0); // Off.
    rustcord_enabled[ANONYMISE_FILE_NAMES] = 1;
    expect("MY HOLIDAY \xc3\xa9.2024.png", 0, 18);
    expect("SPOILER_ME.png", 8, 10);
    expect("SPOILER_", 0, 8);
    expect("NOTES", 0, 5);
    expect(".BASHRC", 0, 7);
    expect("", 0, 0);
    puts("TEST_ANONYMISE_FILE_NAMES_OK");
}
