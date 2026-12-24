#include "../plugins/rustcord.c"
#include "../plugins/linux.c"
#include <assert.h>
#include <sys/stat.h>

const char *__asan_default_options(void) { return "intercept_memmem=0"; } // It reads the whole program.
void rustcord_load_settings(void) {}
int rustcord_update_at_start(void) { return 0; }
void rustcord_start_settings(void) {}
void rustcord_start_updates(void) {}
void rustcord_start_whats_new(void) {}
void rustcord_start_custom_css(void) {}
void rustcord_start_block_analytics(void) {}
void rustcord_start_badges(void) {}
void rustcord_start_message_logger(void) {}
void rustcord_start_silent_typing(void) {}
void rustcord_start_no_reply_mention(void) {}
void rustcord_start_clear_urls(void) {}
void rustcord_start_anonymise_file_names(void) {}
void rustcord_start_platform_viewer(void) {}
void rustcord_start_relationship_notifier(void) {}
void rustcord_start_client(void) {}
void rustcord_start_new_sessions(void) {}
void rustcord_start_call_timer(void) {}
void rustcord_start_read_all_notifications(void) {}
void rustcord_start_no_f1(void) {}

// Functions to find: each adds a number to its argument.
#define ADD(name, n) \
    ".globl " name "\n.type " name ", @function\n" name ":\n.cfi_startproc\n" \
    "push %rbx\n.byte 0x48, 0x81, 0xec\n.long 0x90\nlea " #n "(%rdi), %rax\nadd $0x90, %rsp\npop %rbx\nret\n.cfi_endproc\n"
__asm__(".text\n" ADD("one", 0x11) ADD("two", 0x22) ADD("twin", 0x33) ADD("other_twin", 0x33));
size_t one(size_t), two(size_t), twin(size_t), other_twin(size_t);
// A function that calls another through a pointer, gives it an address, then ends in it. A direct call follows.
void caller(void);
extern void *callee;
__asm__(".text\n.globl caller\n.type caller, @function\ncaller:\nnop\ncall *callee(%rip)\nlea callee(%rip), %rdi\njmp *callee(%rip)\ncall twin\n.data\n.globl callee\ncallee: .quad twin\n.text\n");

static size_t hook_one(size_t), hook_two(size_t);

// A table of events like Discord's, between other data.
static void *created(void *out, void *state, Event *event, void *extra) { (void)state, (void)event, (void)extra; return out; }
static void *new_handler(void *out, void *state, Event *event, void *extra) { (void)out, (void)state, (void)event; return extra; }
static struct { Entry before, entries[7]; const char *after[3]; } table = {
    {"some/file.rs", 12, (EventHandler)5}, {{"FIRST", 5, created}, {"READY", 5, created}, {"MESSAGE_CREATE", 14, created}, {"MESSAGE_DELETE", 14, created},
        {"MESSAGE_DELETE_BULK", 19, created}, {"MESSAGE_UPDATE", 14, created}, {"LAST", 4, created}}, {"not_an_event", (const char *)12, "x"},
};
static struct { const char *before[2]; Icon list[3]; const char *end; size_t len; Icon after; } icon_table = {{(char *)-1, (char *)1}, {{"A", 1, {5}}, {"Accessibility", 13, {5}}, {"Eye", 3, {5}}}, NULL, 9, {"After", 5, {0}}};
static const Function list[] = {
    {"one", "53 48 81 ec ?? ?? ?? ?? 48 8d 47 11", hook_one, 0, NULL},
    {"two", "53 48 81 ec ?? ?? ?? ?? 48 8d 47 22", hook_two, 19, NULL},
};
static Function *functions; // Not in the data of the program, where pointers are replaced.
static size_t hook_one(size_t n) { return ((size_t (*)(size_t))functions[0].original)(n) + 1000; }
static size_t hook_two(size_t n) { return ((size_t (*)(size_t))functions[1].original)(n) + 2000; }
static size_t (*volatile pointer)(size_t) = one;

int main(void) {
    functions = memcpy(malloc(sizeof list), list, sizeof list);

    // Nothing changes if a function is missing or not the only one.
    Function twins[] = {functions[0], {"twin", "53 48 81 ec ?? ?? ?? ?? 48 8d 47 33", NULL, 0, NULL}, {"none", "53 48 81 ec 00", NULL, 0, NULL}};
    assert(rustcord_find("Twins", twins, 3) == 2 && twins[0].original == (void *)one && !twins[1].original && !twins[2].original);
    rustcord_hook("Twins", twins, 3);
    assert(!strcmp(broken, "Twins") && pointer(1) == 0x12);
    // Without a name, it can be missing.
    Function optional[] = {functions[0], {NULL, twins[1].code, NULL, 0, NULL}, {NULL, twins[2].code, NULL, 0, NULL}};
    assert(!rustcord_find("Optional", optional, 3) && !strcmp(broken, "Twins") && optional[0].original && !optional[1].original && !optional[2].original);

    // Copies are found if all of them are in the list.
    Function copies_of_twin[] = {twins[1], functions[0], twins[1]};
    assert(!rustcord_find("Copies", copies_of_twin, 3) && copies_of_twin[0].original != copies_of_twin[2].original);
    for (int i = 0; i < 3; i += 2) assert(copies_of_twin[i].original == (void *)twin || copies_of_twin[i].original == (void *)other_twin);

    // One of two codes is enough, and so is one of several copies. The number after some code, or none.
    Function either[] = {{"one", "00 11|53 48 81 ec ?? ?? ?? ?? 48 8d 47 11", NULL, 0, NULL}, {"two", "53 48 81 ec ?? ?? ?? ?? 48 8d 47 22|00 11", NULL, 0, NULL}, twins[1]};
    Function more[] = {twins[1], twins[1], twins[1], functions[1], functions[1]};
    assert(rustcord_find("Either", either, 3) == 1 && either[0].original == (void *)one && either[1].original == (void *)two && !either[2].original);
    assert(!rustcord_find("More", more, 5) && more[0].original && more[1].original && !more[2].original && more[3].original == (void *)two && !more[4].original);
    *broken = 0, strcpy(broken, "Twins");
    static const unsigned char some_code[0x320] = {1, 2, 3, 0x78, 0x56, 0x34, 0x12, [0x202] = 9, 1};
    const Function code = {.original = (void *)some_code};
    assert(rustcord_number(&code, "02 03") == 0x12345678 && rustcord_number(&code, "05|01 ?? 03") == 0x12345678);
    assert(!rustcord_number(&code, "02 04|05") && !rustcord_number(&code, "09") && !rustcord_number(&(Function){0}, "02"));

    // Pointers, then code.
    rustcord_hook("Both", functions, 2);
    assert(!strcmp(broken, "Twins"));
    assert(pointer(1) == 0x12 + 1000 && one(1) == 0x12);
    assert(two(1) == 0x23 + 2000);

    Function with_call = {.original = (void *)caller};
    assert(rustcord_called(&with_call, 7) == &callee && rustcord_called(&with_call, 14) == (void *)twin);
    assert(rustcord_called(&with_call, 1) == (void *)twin && rustcord_called(&with_call, 20) == (void *)twin && !rustcord_called(&with_call, 0) && !rustcord_called(&(Function){0}, 1));

    // Bytes that the data has twice. They are made here, or the text to search would be a third.
    static char copies[2][16] = {"_wice", "_wice"};
    char wanted[16];
    copies[0][0] = copies[1][0] = 't';
    strcpy(wanted, copies[0]);
    void *found = rustcord_search(NULL, wanted, 6);
    assert(found == copies[0] && (found = rustcord_search(found, wanted, 6)) == copies[1] && !rustcord_search(found, wanted, 6));

    // Data that is read-only can change.
    static const char constant[] = "constant";
    const char *volatile text = constant;
    rustcord_write((void *)text, "CON", 3);
    assert(!memcmp(text, "CONstant", 8));

    char path[4096];
    setenv("XDG_CONFIG_HOME", "/c", 1);
    rustcord_path(path, "x");
    assert(!strcmp(path, "/c/rustcord/x"));
    unsetenv("XDG_CONFIG_HOME");
    setenv("HOME", "/h", 1);
    rustcord_path(path, "x");
    assert(!strcmp(path, "/h/.config/rustcord/x"));

    // Events, up to both ends of the table.
    const char *const names[] = {"FIRST", "LAST", "MESSAGE_DELETE_BULK", "READY"};
    for (int i = 0; i < 4; i++) assert(rustcord_on(names[i], new_handler) == created && rustcord_on(names[i], new_handler) == new_handler);
    assert(!rustcord_on("some/file.rs", new_handler) && !rustcord_on("not_an_event", new_handler) && !rustcord_on("MESSAGE", new_handler) && !rustcord_on("", new_handler));
    int changed = 0;
    for (int i = 0; i < 7; i++) changed += ((volatile Entry *)table.entries)[i].handler == new_handler;
    assert(changed == 4 && table.before.handler == (EventHandler)5);

    // Icons, up to the end of their table.
    assert(!rustcord_icon("A") && rustcord_icon("Accessibility") == 1 && rustcord_icon("Eye") == 2 && rustcord_icon("Ey") == NO_ICON && rustcord_icon("After") == NO_ICON && icons == icon_table.list);

    // Notifications can have HTML tags, but names must not become some.
    char folder[] = "/tmp/rustcord-test-XXXXXX", told[256] = {0};
    assert(mkdtemp(folder) && !chdir(folder));
    FILE *file = fopen("notify-send", "w");
    fputs("#!/bin/sh\nprintf '%s|' \"$@\" > new; mv new told\n", file);
    assert(!fclose(file) && !chmod("notify-send", 0700));
    snprintf(path, sizeof path, "%s:%s", folder, getenv("PATH"));
    setenv("PATH", path, 1);
    rustcord_notify("-a <b>\"$HOME\" & `x`\n\\");
    for (int i = 0; i < 500 && access("told", R_OK); i++) usleep(10000);
    file = fopen("told", "r");
    assert(file && fread(told, 1, sizeof told - 1, file) && !strcmp(told, "-a|RustCord|RustCord|-a &lt;b>\"$HOME\" &amp; `x`\n\\|"));
    fclose(file), unlink("told"), unlink("notify-send");

    // Someone clicks on the button, or does not. Old versions of notify-send have none.
    for (int n = 0; n < 3; n++) {
        file = fopen("notify-send", "w");
        fprintf(file, "#!/bin/sh\n[ \"$1\" = --help ] && echo %s && exit\nprintf '%%s|' \"$@\" > told\necho %s\n", n == 2 ? "none" : "' --action'", n ? "" : "click");
        assert(!fclose(file) && !chmod("notify-send", 0700));
        assert(rustcord_ask("It's \"$HOME\"", "Do it") == !n);
        memset(told, 0, sizeof told), file = fopen("told", "r");
        assert(file && fread(told, 1, sizeof told - 1, file) && strstr(told, "|It's \"$HOME\"|") && !strstr(told, "click=Do it") == (n == 2));
        fclose(file), unlink("told"), unlink("notify-send");
    }

    // A download only replaces the file once it is complete.
    file = fopen("curl", "w");
    fputs("#!/bin/sh\nfor a; do case $before in -o) to=$a;; esac; before=$a; done\nprintf %s \"$a\" > \"$to\"\n[ \"$a\" != http://bad ]\n", file);
    assert(!fclose(file) && !chmod("curl", 0700));
    assert(!rustcord_download("http://a/b?c&d", "a file") && rustcord_download("http://bad", "a file") && rustcord_download("http://a'", "a file"));
    memset(told, 0, sizeof told), file = fopen("a file", "r");
    assert(file && fread(told, 1, sizeof told - 1, file) && !strcmp(told, "http://a/b?c&d"));
    fclose(file), unlink("a file"), unlink("a file.new"), unlink("curl");

    // Only Discord gets RustCord again, in all the ways that it opens itself.
    char *no_arguments[] = {"x", NULL}, *browser[] = {"x", "--url", "--type=renderer", NULL};
    assert(is_discord("/usr/share/discord/discord", no_arguments) && is_discord("a/bin/discord-phoenix", no_arguments) && is_discord("Discord", no_arguments));
    assert(!is_discord("a/discord-phoenix", browser) && !is_discord("/home/discord/firefox", no_arguments) && !is_discord("xdg-open", no_arguments) && !is_discord("", no_arguments));
    preload = "LD_PRELOAD=";
    for (int n = 0; n < 2; n++) {
        const char *program = n ? "./other" : "./discord";
        pid_t pid;
        int status;
        file = fopen(program, "w");
        fputs("#!/bin/sh\n[ \"$A\" = b ] && [ \"$1\" = c ] && [ -z \"$LD_PRELOAD\" ] && exit ${LD_PRELOAD+5}\nexit 1\n", file);
        assert(!fclose(file) && !chmod(program, 0700));
        assert(!start_program(&pid, program, NULL, NULL, (char *[]){"x", "c", NULL}, (char *[]){"A=b", NULL}) && waitpid(pid, &status, 0) == pid);
        assert(WIFEXITED(status) && WEXITSTATUS(status) == (n ? 0 : 5));
        unlink(program);
    }

    // After two crashes, one start is without RustCord. A normal exit is not a crash.
    setenv("XDG_CONFIG_HOME", folder, 1);
    assert(is_safe() && access(rustcord_starting, F_OK)); // The folder is not there yet.
    assert(!mkdir("rustcord", 0700));
    for (int i = 0; i < 2; i++) assert(is_safe() && is_safe() && !is_safe() && access(rustcord_starting, F_OK));
    for (int code = 0; code < 2; code++) {
        int status;
        assert(is_safe() && !access(rustcord_starting, F_OK));
        pid_t pid = fork();
        if (!pid) quit(code);
        assert(waitpid(pid, &status, 0) == pid && WEXITSTATUS(status) == code && (access(rustcord_starting, F_OK) == 0) == code);
    }
    unlink(rustcord_starting), rmdir("rustcord"), rmdir(folder);
    puts("TEST_RUSTCORD_OK");
}
