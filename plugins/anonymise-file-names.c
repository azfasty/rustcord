// Replaces the names of the files you send with random letters of the same length. The extension stays.
// shortcut: Discord itself still receives the real name when the file is uploaded; change that request too if it matters.
#define _GNU_SOURCE
#include <stdio.h>
#include <string.h>
#include <sys/random.h>
#include "rustcord.h"

typedef struct { size_t capacity; char *at; size_t len; } String;

static void *write_file(char *file, void *out);
static Function function = FUNCTION( // a file of a new message, to JSON
        "\x41\x57\x41\x56\x41\x54\x53\x48\x83\xec\x28\x49\x89\xf6\x48\x89\xfb\x48\x8d\x35\x02\x7c\x7a\xeb", write_file, NULL);

static void anonymise(char *name, size_t len) {
    const char *dot = memrchr(name, '.', len);
    size_t end = dot && dot != name ? (size_t)(dot - name) : len;
    for (size_t i = len > 8 && !memcmp(name, "SPOILER_", 8) ? 8 : 0; i < end; i++) {
        unsigned char random = 0;
        (void)!getrandom(&random, 1, 0);
        name[i] = 'a' + random % 26;
    }
}

static void *write_file(char *file, void *out) {
    String *name = (String *)(file + 0x28);
    if (rustcord_enabled[ANONYMISE_FILE_NAMES] && name->at && name->len <= name->capacity) anonymise(name->at, name->len);
    return ((void *(*)(char *, void *))function.original)(file, out);
}

__attribute__((constructor)) static void start_anonymise_file_names(void) {
    fputs(rustcord_hook(&function, 1) ? "RustCord: anonymise-file-names ready\n" : "RustCord: anonymise-file-names did not find its function\n", stderr);
}
