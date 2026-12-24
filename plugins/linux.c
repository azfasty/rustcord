// How RustCord works in Discord for Linux, which loads it because of LD_PRELOAD.
#ifdef __linux__
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "platform.h"

static Program program;

__attribute__((no_sanitize("address")))
static int read_program(struct dl_phdr_info *info, size_t size, void *data) {
    (void)size, (void)data;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *ph = &info->dlpi_phdr[i];
        char *at = (char *)(info->dlpi_addr + ph->p_vaddr);
        if (ph->p_type == PT_GNU_EH_FRAME) program.list = (unsigned char *)at;
        if (ph->p_type == PT_LOAD && program.count < 24) program.parts[program.count++] = (Part){at, at + ph->p_filesz, !!(ph->p_flags & PF_X), !!(ph->p_flags & PF_W)};
    }
    if (program.list && program.list[2] == 0x03 && program.list[3] == 0x3b) program.functions = *(const uint32_t *)(program.list + 8); // Or not the usual format.
    return 1; // The first object is the main program.
}

const Program *rustcord_program(void) {
    if (!program.count) dl_iterate_phdr(read_program, NULL);
    return &program;
}

__attribute__((no_sanitize("address")))
const unsigned char *rustcord_function(size_t index) {
    return program.list + ((const int32_t (*)[2])(program.list + 12))[index][0];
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
void rustcord_replace(Function *functions, int count) {
    const Program *discord = rustcord_program();
    uintptr_t page = sysconf(_SC_PAGESIZE);
    for (const Part *part = discord->parts; part < discord->parts + discord->count; part++) {
        void **p = (void **)(((uintptr_t)part->start + 7) & ~7ul);
        for (; part->has_pointers && p + 1 <= (void **)part->end; p++)
            for (Function *f = functions; f < functions + count; f++)
                if (*p == f->original && f->hook && f->original && !f->moved && !mprotect((void *)((uintptr_t)p & -page), page, PROT_READ | PROT_WRITE)) *p = f->hook;
    }
    for (Function *f = functions; f < functions + count; f++) if (f->hook && f->original && f->moved) redirect(f);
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

void rustcord_write(void *at, const void *bytes, size_t len) {
    uintptr_t first = (uintptr_t)at & -sysconf(_SC_PAGESIZE);
    if (!mprotect((void *)first, (uintptr_t)at + len - first, PROT_READ | PROT_WRITE)) memcpy(at, bytes, len);
}

void rustcord_path(char path[4096], const char *name) {
    const char *config = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (config && *config) snprintf(path, 4096, "%s/rustcord/%s", config, name);
    else snprintf(path, 4096, "%s/.config/rustcord/%s", home ? home : "", name);
}

int rustcord_run(const char *command, const char *argument) {
    char *const arguments[] = {"sh", "-c", (char *)command, (char *)argument, NULL};
    pid_t pid;
    int status;
    return !posix_spawnp(&pid, "sh", NULL, NULL, arguments, environ) && waitpid(pid, &status, 0) == pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

// With update.sh, which install.sh puts next to the library.
int rustcord_update(int is_start) {
    char path[4096];
    Dl_info library;
    if (!dladdr(&program, &library) || !strchr(library.dli_fname, '/')) return FAILED;
    snprintf(path, sizeof path, "%.*s/update.sh", (int)(strrchr(library.dli_fname, '/') - library.dli_fname), library.dli_fname);
    if (access(path, F_OK)) return NOT_FROM_GITHUB;
    int result = rustcord_run(is_start ? "LD_PRELOAD= exec sh \"$0\" start" : "LD_PRELOAD= exec sh \"$0\" now", path);
    return result < 0 || result > NOT_FROM_GITHUB ? FAILED : result;
}

Pair rustcord_pair(void *function, const uint64_t a[6]) { return ((Pair (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t))function)(a[0], a[1], a[2], a[3], a[4], a[5]); }

int rustcord_download(const char *url, const char *path) {
    char command[1024];
    int len = snprintf(command, sizeof command, "curl -fsSL --max-time 60 -o \"$0.new\" '%s' && mv \"$0.new\" \"$0\"", url);
    return len < (int)sizeof command && !strchr(url, '\'') ? rustcord_run(command, path) : -1;
}

void rustcord_open(const char *what) { rustcord_run("xdg-open \"$0\" &", what); }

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

// Old versions of notify-send cannot tell if someone clicked.
int rustcord_ask(const char *text, const char *button) {
    char command[512];
    snprintf(command, sizeof command, "if notify-send --help | grep -q -e --action; then [ \"$(notify-send -a RustCord -A default='%s' -A click='%s' RustCord \"$0\")\" ]; "
        "else notify-send -a RustCord RustCord \"$0\"; false; fi", button, button);
    return !rustcord_run(command, text);
}

// Discord opens itself again after Ctrl+R or an update. It needs RustCord again then, but the other programs that it opens do not.
static char *preload; // What to add to the environment.

void rustcord_restart(void) {
    rustcord_run("(while kill -0 $PPID; do sleep 0.1; done; exec env \"$0\" discord) > /dev/null 2>&1 &", preload);
    kill(getpid(), SIGTERM);
}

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
        unlink(rustcord_starting);
    }
    return posix_spawnp(pid, file, actions, attributes, arguments, environment);
}

static void quit(int status) {
    if (!status) unlink(rustcord_starting);
    _exit(status);
}

__attribute__((constructor)) static void start(int argc, char **argv) {
    // Discord's launcher loads this too, and so does the copy of Discord that waits to open it again. They
    // have to give LD_PRELOAD to Discord, so leave them alone.
    static Function calls[] = {{"start a program", NULL, start_program, 0, posix_spawnp}, {"quit", NULL, quit, 0, _exit}};
    char path[4096];
    ssize_t len = readlink("/proc/self/exe", path, sizeof path - 1);
    path[len < 0 ? 0 : len] = 0;
    const char *name = strrchr(path, '/'), *libraries = getenv("LD_PRELOAD");
    if (!name || strcmp(name, "/discord-phoenix") || (argc > 1 && !strcmp(argv[1], "--phoenix-linux-relaunch"))) return;
    if (libraries && asprintf(&preload, "LD_PRELOAD=%s", libraries) > 0) rustcord_replace(calls, 2);
    rustcord_load_settings();
    if (rustcord_update_at_start()) execv("/proc/self/exe", argv); // Before anything that could crash. Discord starts again at once, with the new library.
    unsetenv("LD_PRELOAD");
    rustcord_start();
}
#endif
