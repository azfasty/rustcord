// Starts the plugins in Discord, and finds and hooks its functions for them.
#define _GNU_SOURCE
#include <link.h>
#include <pthread.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "rustcord.h"

typedef struct { unsigned char bytes[256], known[256]; int len, matches, copy, copies; } Code;
typedef struct { Function *functions; Code *codes; int count; } Request;

static char broken[256]; // The plugins that miss a function.

static Code parse(const char *text) {
    Code code = {0};
    for (; text[0] && text[1] && code.len < 256; text += text[2] ? 3 : 2, code.len++) {
        code.known[code.len] = text[0] == '?' ? 0 : 0xff;
        code.bytes[code.len] = text[0] == '?' ? 0 : strtoul((char[]){text[0], text[1], 0}, NULL, 16);
    }
    return code;
}

static int is_code(const unsigned char *at, const Code *code) {
    for (int i = 0; i < code->len; i++) if ((at[i] & code->known[i]) != code->bytes[i]) return 0;
    return 1;
}

// Only looks where functions start, which the program lists for its error handling.
__attribute__((no_sanitize("address")))
static int find(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Request *request = data;
    const unsigned char *list = NULL, *start = NULL, *end = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        const unsigned char *at = (const unsigned char *)(info->dlpi_addr + ph->p_vaddr);
        if (ph->p_type == PT_GNU_EH_FRAME) list = at;
        if (ph->p_type == PT_LOAD && ph->p_flags & PF_X) start = at, end = at + ph->p_filesz;
    }
    if (!list || !start || list[2] != 0x03 || list[3] != 0x3b) return 1; // Not the usual format.
    uint32_t count = *(const uint32_t *)(list + 8);
    const int32_t (*entries)[2] = (const void *)(list + 12);
    for (uint32_t i = 0; i < count; i++) {
        const unsigned char *at = list + entries[i][0];
        if (at < start || at >= end) continue;
        for (int n = 0; n < request->count; n++) {
            Code *code = &request->codes[n];
            if (end - at < code->len || !is_code(at, code)) continue;
            if (code->matches++ == code->copy) request->functions[n].original = (void *)at;
        }
    }
    return 1; // The first object is the main program.
}

void rustcord_missing(const char *plugin, const char *name) {
    fprintf(stderr, "RustCord: %s: \"%s\" not found\n", plugin, name);
    if (!strstr(broken, plugin)) snprintf(broken + strlen(broken), sizeof broken - strlen(broken), "%s%s", *broken ? ", " : "", plugin);
}

int rustcord_find(const char *plugin, Function *functions, int count) {
    Code codes[count];
    int missing = 0;
    for (int n = 0; n < count; n++) {
        codes[n] = parse(functions[n].code), functions[n].original = NULL;
        for (int i = 0; i < count; i++) if (!strcmp(functions[i].code, functions[n].code)) codes[n].copies++, codes[n].copy += i < n;
    }
    dl_iterate_phdr(find, &(Request){functions, codes, count});
    for (int n = 0; n < count; n++) {
        if (codes[n].matches == codes[n].copies) continue;
        functions[n].original = NULL; // Calling the wrong one would crash.
        rustcord_missing(plugin, functions[n].name);
        missing++;
    }
    return missing;
}

static void *jump(unsigned char *at, void *target) {
    memcpy(at, (unsigned char[]){0xff, 0x25, 0, 0, 0, 0}, 6); // To the address that follows.
    return memcpy(at + 6, &target, 8);
}

// The first bytes go to a new page that then continues in the function, which starts with a jump.
static void redirect(Function *function) {
    unsigned char *code = function->original;
    uintptr_t page = sysconf(_SC_PAGESIZE), first = (uintptr_t)code & -page;
    size_t len = (uintptr_t)code + function->moved - first;
    unsigned char *copy = mmap(NULL, page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (copy == MAP_FAILED) return;
    memcpy(copy, code, function->moved);
    jump(copy + function->moved, code + function->moved);
    if (mprotect(copy, page, PROT_READ | PROT_EXEC) || mprotect((void *)first, len, PROT_READ | PROT_WRITE | PROT_EXEC)) return;
    function->original = copy;
    jump(code, function->hook);
    mprotect((void *)first, len, PROT_READ | PROT_EXEC);
}

__attribute__((no_sanitize("address")))
static int replace(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Request *request = data;
    uintptr_t page = sysconf(_SC_PAGESIZE);
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        void **p = (void **)((info->dlpi_addr + ph->p_vaddr + 7) & ~7ul);
        void **end = (void **)(info->dlpi_addr + ph->p_vaddr + ph->p_filesz);
        for (; p + 1 <= end; p++)
            for (Function *f = request->functions; f < request->functions + request->count; f++)
                if (*p == f->original && f->hook && f->original && !f->moved && !mprotect((void *)((uintptr_t)p & -page), page, PROT_READ | PROT_WRITE)) *p = f->hook;
    }
    return 1;
}

void rustcord_replace(Function *functions, int count) {
    dl_iterate_phdr(replace, &(Request){functions, NULL, count});
    for (Function *f = functions; f < functions + count; f++) if (f->hook && f->original && f->moved) redirect(f);
}

void rustcord_hook(const char *plugin, Function *functions, int count) {
    if (!rustcord_find(plugin, functions, count)) rustcord_replace(functions, count);
}

void *rustcord_called(const Function *function, size_t offset) {
    const unsigned char *at = (const unsigned char *)function->original + offset;
    int32_t distance;
    if (!function->original) return NULL;
    if (at[0] == 0xe8) { memcpy(&distance, at + 1, sizeof distance); return (void *)(at + 5 + distance); }
    int points = at[0] == 0x48 && at[1] == 0x8d && at[2] == 0x3d; // An address given to a function.
    if (!points && (at[0] != 0xff || (at[1] != 0x15 && at[1] != 0x25))) return NULL; // Not a call through a pointer.
    at += points ? 7 : 6;
    memcpy(&distance, at - 4, sizeof distance);
    return points ? (void *)(at + distance) : *(void *const *)(at + distance);
}

typedef struct { const char *previous; const void *bytes; size_t len; char *found; } Search;

__attribute__((no_sanitize("address")))
static int search(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size;
    Search *request = data;
    for (int i = 0; i < info->dlpi_phnum && !request->found; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        const char *at = (const char *)(info->dlpi_addr + ph->p_vaddr), *end = at + ph->p_filesz;
        if (ph->p_type != PT_LOAD || ph->p_flags & PF_X || request->previous >= end) continue;
        if (request->previous >= at) at = request->previous + 1;
        request->found = memmem(at, end - at, request->bytes, request->len);
    }
    return 1; // The first object is the main program.
}

void *rustcord_search(const void *previous, const void *bytes, size_t len) {
    Search request = {previous, bytes, len, NULL};
    dl_iterate_phdr(search, &request);
    return request.found;
}

void rustcord_write(void *at, const void *bytes, size_t len) {
    uintptr_t first = (uintptr_t)at & -sysconf(_SC_PAGESIZE);
    if (!mprotect((void *)first, (uintptr_t)at + len - first, PROT_READ | PROT_WRITE)) memcpy(at, bytes, len);
}

// Discord's table of events, found by four that follow each other.
typedef struct { const char *name; size_t len; EventHandler handler; } Entry;
static struct dl_phdr_info program;
static Entry *events;

__attribute__((no_sanitize("address")))
static int is_event(const Entry *entry) {
    for (int i = 0; i < program.dlpi_phnum && entry->len > 2 && entry->len < 64; i++) {
        const ElfW(Phdr) *ph = &program.dlpi_phdr[i];
        uintptr_t start = program.dlpi_addr + ph->p_vaddr, name = (uintptr_t)entry->name;
        if (ph->p_type == PT_LOAD && name >= start && name + entry->len <= start + ph->p_memsz)
            return strspn(entry->name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") >= entry->len;
    }
    return 0;
}

__attribute__((no_sanitize("address")))
static int is_named(const Entry *entry, const char *name) { return entry->len == strlen(name) && is_event(entry) && !memcmp(entry->name, name, entry->len); }

__attribute__((no_sanitize("address")))
static int find_events(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size, (void)data;
    program = *info;
    for (int i = 0; i < info->dlpi_phnum && !events; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_W)) continue;
        uintptr_t at = (info->dlpi_addr + ph->p_vaddr + 7) & ~7ul, end = info->dlpi_addr + ph->p_vaddr + ph->p_filesz;
        for (; at + 4 * sizeof(Entry) <= end && !events; at += 8) {
            Entry *entry = (Entry *)at;
            if (is_named(entry, "MESSAGE_CREATE") && is_named(entry + 1, "MESSAGE_DELETE") && is_named(entry + 2, "MESSAGE_DELETE_BULK") && is_named(entry + 3, "MESSAGE_UPDATE")) events = entry;
        }
    }
    return 1; // The first object is the main program.
}

__attribute__((no_sanitize("address")))
EventHandler rustcord_on(const char *event, EventHandler handler) {
    if (!events) dl_iterate_phdr(find_events, NULL);
    for (int step = -1; events && step < 2; step += 2)
        for (Entry *entry = events; is_event(entry); entry += step) {
            if (!is_named(entry, event)) continue;
            EventHandler before = entry->handler;
            rustcord_write(&entry->handler, &handler, sizeof handler);
            return before;
        }
    return NULL;
}

void rustcord_path(char path[4096], const char *name) {
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (config && *config) snprintf(path, 4096, "%s/rustcord/%s", config, name);
    else snprintf(path, 4096, "%s/.config/rustcord/%s", home ? home : "", name);
}

void rustcord_run(const char *command, const char *argument) {
    char *const arguments[] = {"sh", "-c", (char *)command, (char *)argument, NULL};
    pid_t pid;
    if (!posix_spawnp(&pid, "sh", NULL, NULL, arguments, environ)) waitpid(pid, NULL, 0);
}

void rustcord_notify(const char *text) {
    char *safe = NULL; // Notifications can have a few HTML tags.
    size_t len;
    FILE *out = open_memstream(&safe, &len);
    if (!out) return;
    for (; *text; text++) {
        if (*text == '&') fputs("&amp;", out);
        else if (*text == '<') fputs("&lt;", out);
        else fputc(*text, out);
    }
    if (!fclose(out)) rustcord_run("notify-send -a RustCord RustCord \"$0\" &", safe);
    free(safe);
}

// Discord opens itself again after Ctrl+R or an update. It needs RustCord again then, but the other programs that it opens do not.
static char *preload; // What to add to the environment.
static char starting[4096]; // A file with one byte for each start that ended in a crash.

static int is_discord(const char *file, char *const *arguments) {
    const char *name = strrchr(file, '/');
    if (strncasecmp(name ? name + 1 : file, "discord", 7)) return 0;
    while (*arguments) if (!strncmp(*arguments++, "--type=", 7)) return 0; // A part of its browser.
    return 1;
}

static int start_program(pid_t *pid, const char *file, const posix_spawn_file_actions_t *actions, const posix_spawnattr_t *attributes, char *const *arguments, char *const *environment) {
    size_t count = 0;
    while (environment[count]) count++;
    char *longer[count + 2];
    if (is_discord(file, arguments)) {
        memcpy(longer, environment, count * sizeof *longer);
        longer[count] = preload, longer[count + 1] = NULL;
        environment = longer;
        unlink(starting);
    }
    return posix_spawnp(pid, file, actions, attributes, arguments, environment);
}

static void *start_lasted(void *unused) {
    sleep(10);
    unlink(starting);
    return unused;
}

static void quit(int status) {
    if (!status) unlink(starting);
    _exit(status);
}

// An update of Discord could make RustCord crash it. After two crashes in a row just after it started, it starts once without RustCord.
static int is_safe(void) {
    pthread_t thread;
    rustcord_path(starting, "starting");
    FILE *file = fopen(starting, "a");
    if (!file) return 1;
    fseek(file, 0, SEEK_END);
    int safe = ftell(file) < 2;
    if (safe) fputc('.', file);
    fclose(file);
    if (!safe) unlink(starting);
    else if (!pthread_create(&thread, NULL, start_lasted, NULL)) pthread_detach(thread);
    return safe;
}

__attribute__((constructor)) static void start(int argc, char **argv) {
    // Discord's launcher loads this too, and so does the copy of Discord that waits to open it again. They
    // have to give LD_PRELOAD to Discord, so leave them alone.
    static Function calls[] = {{"start a program", NULL, start_program, 0, posix_spawnp}, {"quit", NULL, quit, 0, _exit}};
    char path[4096], text[400];
    ssize_t len = readlink("/proc/self/exe", path, sizeof path - 1);
    path[len < 0 ? 0 : len] = 0;
    const char *name = strrchr(path, '/'), *libraries = getenv("LD_PRELOAD");
    if (!name || strcmp(name, "/discord-phoenix") || (argc > 1 && !strcmp(argv[1], "--phoenix-linux-relaunch"))) return;
    if (libraries && asprintf(&preload, "LD_PRELOAD=%s", libraries) > 0) rustcord_replace(calls, 2);
    int safe = is_safe();
    if (safe) rustcord_start_settings();
    unsetenv("LD_PRELOAD");
    if (!safe) { rustcord_notify("Discord crashed twice just after it started, so RustCord is off this time. If this happens again, update RustCord."); return; }
    rustcord_start_custom_css();
    rustcord_start_block_analytics();
    rustcord_start_badges();
    rustcord_start_message_logger();
    rustcord_start_silent_typing();
    rustcord_start_no_reply_mention();
    rustcord_start_clear_urls();
    rustcord_start_anonymise_file_names();
    rustcord_start_platform_viewer();
    rustcord_start_relationship_notifier();
    rustcord_start_call_timer();
    rustcord_start_read_all_notifications();
    rustcord_start_no_f1();
    if (!*broken) { fputs("RustCord: ready\n", stderr); return; }
    snprintf(text, sizeof text, "Discord changed. These do not fully work until RustCord is updated: %s.", broken);
    rustcord_notify(text);
}
