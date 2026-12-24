// Replaces the names of the files you send with random letters. Discord still gets the real name
// during the upload.
#define _GNU_SOURCE
#include <string.h>
#ifdef __linux__
#include <sys/random.h>
#endif
#include "rustcord.h"

typedef struct { size_t capacity; char *at; size_t len; } String;

static void *write_file(char *file, void *out);
static Function function = {"file of a new message to JSON",
    SYSTEM("41 56 53 48 83 ec 28 49 89 f6 48 89 fb 48 8b 3e 48 8d 35 ?? ?? ?? ?? ba 01 00 00 00 ff 15 ?? ?? ?? ?? 48 89 "
    "e7 66 c7 07 00 01 4c 89 77 08 48 8d 4b 10 48 8d 35 ?? ?? ?? ?? ba 02 00 00 00 ff 15 ?? ?? ?? ?? 48 85 c0 75 "
    "?? 48 8d 4b 28 48 8d 35 ?? ?? ?? ?? 48 89 e7",
        "56 57 48 83 ec ?? 48 89 d7 48 89 ce 48 8b 0a 48 8d 15 ?? ?? ?? ?? 41 b8 01 00 00 00 e8 ?? ?? ?? ?? 48 8d 4c 24 20 66 "
        "c7 01 00 01 48 89 79 08 4c 8d 4e 10 48 8d 15 ?? ?? ?? ?? 41 b8 02 00 00 00 e8 ?? ?? ?? ?? 48 85 c0 75 ?? 4c 8d 4e 28 "
        "48 8d 15 ?? ?? ?? ??"), write_file, 0, NULL};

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

void rustcord_start_anonymise_file_names(void) { rustcord_hook("AnonymiseFileNames", &function, 1); }
