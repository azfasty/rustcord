// Turns deleted messages red. Preloaded into Phoenix, it swaps the MESSAGE_* handlers in the
// event table (see message-logger.mjs) and answers a deletion with an edit of the same message.
// The edit adds an invisible mark to the text, and every text drawn with that mark becomes red.
#define _GNU_SOURCE
#include <ctype.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef MARK
#define MARK "\xcd\x8f\xcd\x8f" // U+034F twice: invisible, and nobody types it.
#endif
// Phoenix removes most invisible characters, so lines also end with two unusual spaces.
#define LINE_MARK "\xe2\x80\x85\xe2\x80\x86" // U+2005, U+2006

typedef struct { const char *name; size_t name_len; const char *json; size_t json_len; } Event;
typedef void *(*Handler)(void *out, void *state, Event *event, void *extra);
typedef struct { const char *at; size_t len; } Span;

static Handler on_create, on_update;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
// shortcut: a newer message may evict an older one, raise the size if old messages miss their text.
static struct { uint64_t id; char *content; } cache[8192];

static const char *skip_string(const char *p, const char *end) {
    for (p++; p < end && *p != '"'; p++) if (*p == '\\') p++;
    return p + 1;
}

// Raw value of a top-level key in a JSON object, or an empty span.
static Span get(Event *event, const char *key) {
    const char *p = event->json, *end = p + event->json_len;
    size_t key_len = strlen(key);
    int depth = 0;
    while (p < end) {
        if (*p == '"') {
            const char *start = p;
            p = skip_string(p, end);
            while (p < end && strchr(" \t\r\n", *p)) p++;
            if (depth != 1 || p >= end || *p != ':') continue;
            p++;
            while (p < end && strchr(" \t\r\n", *p)) p++;
            if (p >= end || (size_t)(end - start) <= key_len + 1) break;
            if (memcmp(start + 1, key, key_len) || start[key_len + 1] != '"') continue;
            const char *value = p;
            if (*p != '"') return (Span){0}; // Only strings are ever needed.
            p = skip_string(p, end);
            if (p > end) break;
            return (Span){value, p - value};
        }
        if (*p == '{' || *p == '[') depth++;
        if (*p == '}' || *p == ']') depth--;
        p++;
    }
    return (Span){0};
}

static uint64_t message_id(Event *event) {
    Span id = get(event, "id");
    return id.at ? strtoull(id.at + 1, NULL, 10) : 0;
}

static size_t slot(uint64_t id) { return (id >> 22) % (sizeof cache / sizeof *cache); }

static void remember(Event *event) {
    uint64_t id = message_id(event);
    Span content = get(event, "content");
    if (!id || content.len <= 2) return;
    char *copy = strndup(content.at + 1, content.len - 2);
    pthread_mutex_lock(&lock);
    free(cache[slot(id)].content);
    cache[slot(id)].id = id;
    cache[slot(id)].content = copy;
    pthread_mutex_unlock(&lock);
}

// Marks every plain word, since emojis and mentions can split a line into several texts, and every
// line end. Words with special characters are left alone so that links and markdown keep working.
static void write_marked(FILE *out, const char *p) {
    fputs(",\"content\":\"", out);
    while (*p) {
        size_t line = 0;
        while (p[line] && strncmp(p + line, "\\n", 2)) line += p[line] == '\\' && p[line + 1] ? 2 : 1;
        int fence = !strncmp(p, "```", 3);
        for (size_t i = 0; i < line;) {
            size_t word = strcspn(p + i, " ");
            if (word > line - i) word = line - i;
            size_t at = 0, letters = 0;
            for (size_t j = 0; j < word; j++) {
                unsigned char c = p[i + j];
                if (strchr("<>:/@`[]()\\|_*~", c)) { at = 0; break; }
                if (isalnum(c) || c >= 0x80) at = j + 1;
                if (isalpha(c) || c >= 0x80) letters++;
            }
            if (!letters || fence) at = 0;
            fwrite(p + i, 1, at, out);
            if (at) fputs(MARK, out);
            fwrite(p + i + at, 1, word - at, out);
            i += word;
            if (i < line) fputc(p[i++], out);
        }
        if (line && !fence) fputs(" " MARK LINE_MARK, out);
        p += line;
        if (*p) { fputs("\\n", out); p += 2; }
    }
    fputc('"', out);
}

// The edit that replaces a deletion. NULL if the event is not understood.
static char *build_edit(Event *event, size_t *len) {
    static const char *const keys[] = {"id", "channel_id", "guild_id"};
    uint64_t id = message_id(event);
    char *json = NULL;
    FILE *out = id ? open_memstream(&json, len) : NULL;
    if (!out) return NULL;
    fputc('{', out);
    for (int i = 0; i < 3; i++) {
        Span value = get(event, keys[i]);
        if (value.at) fprintf(out, "%s\"%s\":%.*s", i ? "," : "", keys[i], (int)value.len, value.at);
    }
    pthread_mutex_lock(&lock);
    if (cache[slot(id)].id == id) write_marked(out, cache[slot(id)].content);
    // Received before RustCord started, or without text: mark it with a red embed instead.
    else fputs(",\"embeds\":[{\"type\":\"rich\",\"color\":15548997,\"description\":\"Message deleted\"}]", out);
    pthread_mutex_unlock(&lock);
    fputc('}', out);
    if (fclose(out)) return NULL;
    return json;
}

static void *create_hook(void *out, void *state, Event *event, void *extra) {
    remember(event);
    return on_create(out, state, event, extra);
}

static void *update_hook(void *out, void *state, Event *event, void *extra) {
    remember(event);
    return on_update(out, state, event, extra);
}

static void *delete_hook(void *out, void *state, Event *event, void *extra) {
    Event saved = *event;
    size_t len;
    char *json = build_edit(event, &len);
    *event = (Event){"MESSAGE_UPDATE", 14, json ? json : saved.json, json ? len : saved.json_len};
    void *result = on_update(out, state, event, extra);
    *event = saved;
    return result; // json is leaked: Phoenix may still point into it, and it is tiny.
}

// gpui's TextRun: the color comes first, as hue, saturation, lightness, alpha.
typedef struct { float color[4]; char rest[128]; } Run;

#define HOOKS 4
__attribute__((visibility("hidden"))) void *rustcord_originals[HOOKS];

// Called before gpui lays out a text. Returns the runs to use.
__attribute__((visibility("hidden"))) const Run *rustcord_runs(const unsigned char *text, const Run *runs, size_t count) {
    static const float red[4] = {0, 0.85f, 0.61f, 1};
    static _Thread_local Run *copy;
    static _Thread_local size_t capacity;
    // gpui's SharedString: inline, static or reference counted.
    const char *data = text[0] <= 0x17 ? (char *)text + 1 : *(char **)(text + 8) + (text[0] == 0x19 ? 16 : 0);
    size_t len = text[0] <= 0x17 ? text[0] : *(size_t *)(text + 16);
    if (text[0] > 0x19 || !count || (!memmem(data, len, MARK, strlen(MARK)) && !memmem(data, len, LINE_MARK, strlen(LINE_MARK)))) return runs;
    // These functions call each other: the outer one already did it and still reads the copy.
    if (!memcmp(runs[0].color, red, sizeof red)) return runs;
    if (count > capacity) {
        Run *bigger = realloc(copy, count * sizeof *copy);
        if (!bigger) return runs;
        copy = bigger;
        capacity = count;
    }
    memcpy(copy, runs, count * sizeof *copy);
    for (size_t i = 0; i < count; i++) memcpy(copy[i].color, red, sizeof red);
    return copy;
}

// Keeps every argument, including those on the stack, and only replaces the runs (rcx).
#define HOOK(n) \
    "rustcord_hook" #n ":\n" \
    "push %rdi\npush %rsi\npush %rdx\npush %rcx\npush %r8\npush %r9\nsub $72, %rsp\n" \
    "movups %xmm0, (%rsp)\nmovups %xmm1, 16(%rsp)\nmovups %xmm2, 32(%rsp)\nmovups %xmm3, 48(%rsp)\n" \
    "mov %rdx, %rdi\nmov %rcx, %rsi\nmov %r8, %rdx\ncall rustcord_runs\n" \
    "movups (%rsp), %xmm0\nmovups 16(%rsp), %xmm1\nmovups 32(%rsp), %xmm2\nmovups 48(%rsp), %xmm3\nadd $72, %rsp\n" \
    "pop %r9\npop %r8\npop %rcx\npop %rdx\npop %rsi\npop %rdi\n" \
    "mov %rax, %rcx\njmp *rustcord_originals+8*" #n "(%rip)\n"
__asm__(".text\n" HOOK(0) HOOK(1) HOOK(2) HOOK(3));
__asm__(".section .data.rel.ro,\"aw\"\n.balign 8\n.globl rustcord_hooks\n.hidden rustcord_hooks\nrustcord_hooks:\n"
        ".quad rustcord_hook0, rustcord_hook1, rustcord_hook2, rustcord_hook3\n.text\n");
__attribute__((visibility("hidden"))) extern void *const rustcord_hooks[HOOKS];

// The start of every gpui function that receives a text, in rdx, and its runs, in rcx and r8.
#define SIGNATURE(bytes) {bytes, sizeof bytes - 1}
static const struct { const char *bytes; size_t len; } signatures[HOOKS] = {
    SIGNATURE( // shape_text
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x88\x02\x00\x00\x49\x89\xf7\x48\x89\xbc\x24"
        "\xf0\x00\x00\x00\x0f\x28\x94\x24\xc0\x02\x00\x00\xf3\x0f\x11\x84\x24\x8c\x00\x00\x00\x44\x89\x8c"
        "\x24\xc8\x00\x00\x00\xf3\x0f\x11\x8c\x24\xcc\x00\x00\x00\x4b\x8d\x04\xc0\x48\xc1\xe0\x04\x48\x01"
        "\xc8"),
    SIGNATURE( // shape_line
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x28\x0c\x00\x00\xf3\x0f\x11\x4c\x24\x1c\x44"
        "\x89\x4c\x24\x18\x48\x89\x4c\x24\x20\xf3\x0f\x11\x44\x24\x14\x48\x89\x54\x24\x08\x48\x89\x74\x24"
        "\x38\x48\x89\x7c\x24\x30\x48\xc7\x84\x24\x20\x0c\x00\x00\x00\x00\x00\x00\x4c\x89\x44\x24\x28\x4d"
        "\x85\xc0\x0f\x84\xae\x05\x00\x00"),
    SIGNATURE( // discord_text_model, first call
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x98\x0d\x00\x00\xf3\x0f\x11\x54\x24\x24\xf3"
        "\x0f\x11\x44\x24\x1c\x48\x89\xfb\x83\xbc\x24\xd0\x0d\x00\x00\x00\x0f\x85\x5a\x01\x00\x00\x80\xbc"
        "\x24\xe0\x0d\x00\x00\x01\x0f\x85\x4c\x01\x00\x00\x49\x83\x39\x00\x0f\x85\x42\x01\x00\x00\x4d\x89"
        "\xc7\x49\x89\xcd\x49\x89\xd4\x48"),
    SIGNATURE( // discord_text_model
        "\x55\x41\x57\x41\x56\x41\x55\x41\x54\x53\x48\x81\xec\x48\x03\x00\x00\x66\x0f\x7e\x4c\x24\x68\xf3"
        "\x0f\x11\x44\x24\x5c\x49\x89\xcc\x49\x89\xff\x80\xbc\x24\x90\x03\x00\x00\x01\x0f\x94\xc0\x48\x83"
        "\xbc\x24\x80\x03\x00\x00\x00\x0f\x95\xc1\x84\xc1\x0f\x84\xae\x00\x00\x00\x44\x89\xcd\x4d\x89\xc6"
        "\x40\x80\xfd\x02\x0f\x94\x44\x24"),
};

// Each function is called through one pointer, so replacing it is enough. Counts the ones found.
static int hook_text(struct dl_phdr_info *info, size_t size, void *done) {
    (void)size;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X)) continue;
        for (int n = 0; n < HOOKS; n++)
            rustcord_originals[n] = memmem((void *)(info->dlpi_addr + ph->p_vaddr), ph->p_filesz, signatures[n].bytes, signatures[n].len);
    }
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        void **p = (void **)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        void **end = (void **)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 1 <= end; p++) {
            for (int n = 0; n < HOOKS; n++) {
                if (!rustcord_originals[n] || *p != rustcord_originals[n]) continue;
                uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)p & -page;
                if (mprotect((void *)first, page, PROT_READ | PROT_WRITE)) return 1;
                *p = rustcord_hooks[n];
                ++*(int *)done;
                break;
            }
        }
    }
    return 1;
}

static int is_name(struct dl_phdr_info *info, const char *p, const char *name) {
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        uintptr_t start = info->dlpi_addr + ph->p_vaddr;
        if (ph->p_type == PT_LOAD && (uintptr_t)p >= start && (uintptr_t)p + strlen(name) <= start + ph->p_memsz)
            return !memcmp(p, name, strlen(name));
    }
    return 0;
}

typedef struct { const char *name; size_t len; Handler handler; } Entry;

__attribute__((no_sanitize("address"))) // Scanning memory is the point.
static int hook(struct dl_phdr_info *info, size_t size, void *done) {
    (void)size;
    for (int i = 0; i < info->dlpi_phnum && !*(int *)done; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        uintptr_t *p = (uintptr_t *)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        uintptr_t *end = (uintptr_t *)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 12 <= end; p++) {
            Entry *entry = (Entry *)p; // CREATE, DELETE, DELETE_BULK, UPDATE
            if (entry[0].len != 14 || entry[1].len != 13 || entry[3].len != 14) continue;
            if (!is_name(info, entry[0].name, "MESSAGE_CREATE") || !is_name(info, entry[1].name, "MESSAGE_DELETE") ||
                !is_name(info, entry[3].name, "MESSAGE_UPDATE")) continue;
            uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)p & -page;
            if (mprotect((void *)first, (uintptr_t)(entry + 4) - first, PROT_READ | PROT_WRITE)) return 1;
            on_create = entry[0].handler;
            on_update = entry[3].handler;
            entry[0].handler = create_hook;
            entry[1].handler = delete_hook;
            entry[3].handler = update_hook;
            entry[1].len = 14; // Undoes the static patch, which stays as a fallback.
            *(int *)done = 1;
            break;
        }
    }
    return 1; // The first object is the main program.
}

__attribute__((constructor)) static void start(void) {
    int done = 0, red = 0;
    unsetenv("LD_PRELOAD"); // Programs Phoenix opens must not inherit it.
    dl_iterate_phdr(hook, &done);
    if (done) dl_iterate_phdr(hook_text, &red);
    if (done) fprintf(stderr, "RustCord: message-logger ready, red text %d/%d\n", red, HOOKS);
    else fputs("RustCord: message-logger did not find the event table\n", stderr);
}
