// How RustCord works in Discord for Windows, which starts with it because of launcher.c.
#ifdef _WIN32
#define _GNU_SOURCE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <stdint.h>
#include "platform.h"
#undef stat
#undef fputs
#undef fputc
#undef fwrite
#undef fprintf
#undef ftell
#undef fclose
#undef fopen
#undef rename

static Program program;
static const unsigned char *discord;

const Program *rustcord_program(void) {
    char *base = (char *)GetModuleHandleW(NULL);
    discord = (unsigned char *)base;
    const IMAGE_NT_HEADERS *headers = (const void *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_SECTION_HEADER *section = IMAGE_FIRST_SECTION(headers);
    if (program.count) return &program;
    for (int i = 0; i < headers->FileHeader.NumberOfSections && program.count < 24; i++, section++) {
        int is_code = !!(section->Characteristics & IMAGE_SCN_MEM_EXECUTE);
        char *start = base + section->VirtualAddress;
        size_t size = section->Misc.VirtualSize < section->SizeOfRawData ? section->Misc.VirtualSize : section->SizeOfRawData;
        program.parts[program.count++] = (Part){start, start + size, is_code, !is_code && !memcmp(section->Name, ".rdata", 6)};
    }
    const IMAGE_DATA_DIRECTORY *list = &headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    program.list = (unsigned char *)base + list->VirtualAddress;
    program.functions = list->Size / sizeof(RUNTIME_FUNCTION) * 2 - 1;
    return &program;
}

// The list does not have small functions that call no other. Those can start where one of the list ends.
const unsigned char *rustcord_function(size_t index) {
    const RUNTIME_FUNCTION *one = (const RUNTIME_FUNCTION *)program.list + index / 2;
    if (index % 2 == 0) return discord + one->BeginAddress;
    const unsigned char *at = discord + one->EndAddress, *next = discord + one[1].BeginAddress;
    while (at < next && *at == 0xcc) at++;
    return at < next ? at : NULL;
}

// Discord calls its functions directly, so the code of a function changes: it starts with a jump to a place near
// Discord, since a jump that is short enough cannot go far. The bytes that were there run from that place.
typedef struct { unsigned char *code, *place; void *hook; int moved; } Change;
enum { PLACE = 64, CHANGES = 256 };
static Change changes[CHANGES]; // Made once all plugins found their functions, which is with the code as it was.
static int change_count;

static unsigned char *new_place(void) {
    static unsigned char *page;
    static size_t used;
    for (size_t distance = 1 << 16; !page && distance < 1u << 30; distance += 1 << 16) page = VirtualAlloc((void *)(discord - distance), CHANGES * PLACE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    return page && used < CHANGES ? page + PLACE * used++ : NULL;
}

// The length of one of the instructions that functions start with, if it can run elsewhere, or 0.
static int instruction_len(const unsigned char *at) {
    const unsigned char *code = at + ((*at & 0xf0) == 0x40); // After what makes it use 64 bits or the last registers.
    int kind = code[1] >> 6, has_index = kind != 3 && (code[1] & 7) == 4; // How the operand is written.
    int len = code - at + 2 + has_index + (kind == 1 ? 1 : kind == 2 ? 4 : 0);
    if (*code >= 0x50 && *code < 0x58) return code - at + 1; // push
    if ((!kind && (code[1] & 7) == 5) || (has_index && !kind && (code[2] & 7) == 5)) return 0; // Next to the code, or without a register.
    if (*code == 0x89 || *code == 0x8b || *code == 0x8d || *code == 0x88 || *code == 0x31 || *code == 0x85) return len; // mov, lea, xor, test
    if (*code == 0x83) return len + 1; // sub with a small number
    if (*code == 0x81) return len + 4;
    if ((*code & 0xf8) == 0xb8) return code - at + (at != code && (*at & 8) ? 9 : 5); // mov of a number
    if (*code == 0x0f && (code[1] == 0xb6 || code[1] == 0x10 || code[1] == 0x11 || code[1] == 0x28 || code[1] == 0x29)) { // movzx, movups, movaps
        kind = code[2] >> 6, has_index = kind != 3 && (code[2] & 7) == 4;
        if (!kind && ((code[2] & 7) == 5 || has_index)) return 0;
        return code - at + 3 + has_index + (kind == 1 ? 1 : kind == 2 ? 4 : 0);
    }
    return 0;
}

static void jump_near(unsigned char *at, const unsigned char *to) {
    int32_t distance = to - (at + 5);
    *at = 0xe9;
    memcpy(at + 1, &distance, sizeof distance);
}

static void jump_far(unsigned char *at, const void *to) {
    memcpy(at, (unsigned char[]){0xff, 0x25, 0, 0, 0, 0}, 6); // To the address that follows.
    memcpy(at + 6, &to, sizeof to);
}

static int change(Function *function) {
    unsigned char *code = function->original, *place;
    int moved = 0;
    for (Change *old = changes; old < changes + change_count; old++) {
        if (old->code != code) continue;
        function->original = old->hook, old->hook = function->hook; // Another plugin is first, and gets the call after this one.
        jump_far(old->place, function->hook);
        return 1;
    }
    for (int len; moved < 5; moved += len) if (!(len = instruction_len(code + moved))) return 0;
    if (change_count == CHANGES || !(place = new_place())) return 0;
    jump_far(place, function->hook);
    memcpy(place + 16, code, moved);
    jump_near(place + 16 + moved, code + moved);
    changes[change_count++] = (Change){code, place, function->hook, moved};
    function->original = place + 16;
    return 1;
}

void rustcord_replace(Function *functions, int count) {
    for (Function *f = functions; f < functions + count; f++)
        if (f->hook && f->original && !change(f)) rustcord_missing("This version of RustCord", f->name ? f->name : "a function");
}

static void make_changes(void) {
    DWORD before;
    for (const Change *change = changes; change < changes + change_count; change++) {
        if (!VirtualProtect(change->code, change->moved, PAGE_EXECUTE_READWRITE, &before)) continue;
        jump_near(change->code, change->place);
        VirtualProtect(change->code, change->moved, before, &before);
    }
    FlushInstructionCache(GetCurrentProcess(), NULL, 0);
}

void *rustcord_called(const Function *function, size_t offset) {
    const unsigned char *at = (const unsigned char *)function->original + offset;
    int32_t distance;
    if (!function->original) return NULL;
    int points = (at[0] & 0xfb) == 0x48 && at[1] == 0x8d && (at[2] & 0xc7) == 5; // An address given to a function.
    if (!points && at[0] != 0xe8 && at[0] != 0xe9) return NULL; // Not a call.
    at += points ? 7 : 5;
    memcpy(&distance, at - 4, sizeof distance);
    return (void *)(at + distance);
}

// Rust gives both values in registers, which C cannot do on Windows.
void rustcord_call(Pair *out, void *function, const uint64_t arguments[6]) __attribute__((visibility("hidden")));
__asm__(
    ".text\n.globl rustcord_call\n.def rustcord_call; .scl 2; .type 32; .endef\n.seh_proc rustcord_call\nrustcord_call:\n"
    "push %rbx\n.seh_pushreg %rbx\nsub $0x30, %rsp\n.seh_stackalloc 0x30\n.seh_endprologue\n"
    "mov %rcx, %rbx\nmov %rdx, %rax\nmov %r8, %r10\n"
    "mov 0x20(%r10), %r11\nmov %r11, 0x20(%rsp)\nmov 0x28(%r10), %r11\nmov %r11, 0x28(%rsp)\n"
    "mov (%r10), %rcx\nmov 8(%r10), %rdx\nmov 0x10(%r10), %r8\nmov 0x18(%r10), %r9\ncall *%rax\n"
    "mov %rax, (%rbx)\nmov %rdx, 8(%rbx)\nadd $0x30, %rsp\npop %rbx\nret\n.seh_endproc\n");

Pair rustcord_pair(void *function, const uint64_t arguments[6]) {
    Pair out;
    rustcord_call(&out, function, arguments);
    return out;
}

void rustcord_write(void *at, const void *bytes, size_t len) {
    DWORD before;
    if (!VirtualProtect(at, len, PAGE_READWRITE, &before)) return;
    memcpy(at, bytes, len);
    VirtualProtect(at, len, before, &before);
}

static wchar_t *wide(const char *text) { // To be freed.
    int len = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    wchar_t *out = calloc(len + 1, sizeof *out);
    if (out) MultiByteToWideChar(CP_UTF8, 0, text, -1, out, len);
    return out;
}

void rustcord_path(char path[4096], const char *name) {
    wchar_t folder[1024];
    char text[3072] = "";
    DWORD len = GetEnvironmentVariableW(L"APPDATA", folder, 1024);
    if (len && len < 1024) WideCharToMultiByte(CP_UTF8, 0, folder, -1, text, sizeof text, NULL, NULL);
    snprintf(path, 4096, "%s\\rustcord\\%s", text, name);
}

void *rustcord_memmem(const void *at, size_t len, const void *bytes, size_t count) {
    const char *p = at, *end = p + len;
    if (!count) return (void *)at;
    while (p && (size_t)(end - p) >= count && (p = memchr(p, *(const char *)bytes, end - p - count + 1))) {
        if (!memcmp(p, bytes, count)) return (void *)p;
        p++;
    }
    return NULL;
}

// Starts like no real file does.
typedef struct { uint64_t kind; char **at; size_t *len, size; int is_full; } Memory;
#define MEMORY UINT64_C(0xffee52757374436f)

static Memory *memory(FILE *file) { return *(const uint64_t *)file == MEMORY ? (Memory *)file : NULL; }

FILE *rustcord_memory(char **at, size_t *len) {
    Memory *out = calloc(1, sizeof *out);
    *at = calloc(1, 64), *len = 0;
    if (!out || !*at) { free(out), free(*at), *at = NULL; return NULL; }
    *out = (Memory){MEMORY, at, len, 64, 0};
    return (FILE *)out;
}

size_t rustcord_put(const void *at, size_t size, size_t count, FILE *file) {
    Memory *out = memory(file);
    size_t len = size * count;
    if (!out) return fwrite(at, size, count, file);
    if (*out->len + len >= out->size) {
        size_t longer = 2 * (*out->len + len) + 64;
        char *more = realloc(*out->at, longer);
        if (!more) { out->is_full = 1; return 0; }
        *out->at = more, out->size = longer;
    }
    memcpy(*out->at + *out->len, at, len);
    *out->len += len;
    (*out->at)[*out->len] = 0;
    return count;
}

int rustcord_puts(const char *text, FILE *file) { return rustcord_put(text, 1, strlen(text), file) == strlen(text) ? 0 : EOF; }
int rustcord_putc(int byte, FILE *file) { return rustcord_put(&(char){byte}, 1, 1, file) == 1 ? byte : EOF; }
long rustcord_tell(FILE *file) { return memory(file) ? (long)*memory(file)->len : ftell(file); }

int rustcord_printf(FILE *file, const char *format, ...) {
    char *text = NULL;
    va_list values;
    va_start(values, format);
    int len = vasprintf(&text, format, values);
    va_end(values);
    if (len < 0) return len;
    rustcord_put(text, 1, len, file);
    free(text);
    return len;
}

int rustcord_close(FILE *file) {
    Memory *out = memory(file);
    if (!out) return fclose(file);
    int is_full = out->is_full;
    free(out);
    return is_full ? EOF : 0;
}

FILE *rustcord_open_file(const char *path, const char *mode) {
    wchar_t *name = wide(path), how[8] = L"";
    for (int i = 0; mode[i] && i < 5; i++) how[i] = strchr(mode, 'x') && mode[i] == 'a' ? L'w' : mode[i], how[i + 1] = L'b';
    FILE *file = name ? _wfopen(name, how) : NULL;
    free(name);
    return file;
}

int rustcord_stat(const char *path, struct stat *info) {
    wchar_t *name = wide(path);
    struct _stat64 real;
    int result = name ? _wstat64(name, &real) : -1;
    if (!result) *info = (struct stat){.st_mode = real.st_mode, .st_size = real.st_size, .st_mtime = real.st_mtime};
    free(name);
    return result;
}

int rustcord_remove(const char *path) {
    wchar_t *name = wide(path);
    int result = name && DeleteFileW(name) ? 0 : -1;
    free(name);
    return result;
}

int rustcord_rename(const char *from, const char *to) {
    wchar_t *before = wide(from), *after = wide(to);
    int result = before && after && MoveFileExW(before, after, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
    free(before), free(after);
    return result;
}

int rustcord_make_folder(const char *path) {
    wchar_t *name = wide(path);
    int result = name && CreateDirectoryW(name, NULL) ? 0 : -1;
    free(name);
    return result;
}

int rustcord_exists(const char *path) {
    wchar_t *name = wide(path);
    int result = name && GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES ? 0 : -1;
    free(name);
    return result;
}

static DWORD WINAPI open_what(void *what) {
    wchar_t *name = what, *end = wcsrchr(name, L'.');
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    // Windows often has no program for .css files.
    if (end && !wcscmp(end, L".css")) {
        wchar_t quoted[4100];
        swprintf(quoted, 4100, L"\"%ls\"", name);
        ShellExecuteW(NULL, NULL, L"notepad.exe", quoted, NULL, SW_SHOWNORMAL);
    } else ShellExecuteW(NULL, L"open", name, NULL, NULL, SW_SHOWNORMAL);
    CoUninitialize();
    free(name);
    return 0;
}

void rustcord_open(const char *what) {
    HANDLE thread = CreateThread(NULL, 0, open_what, wide(what), 0, NULL);
    if (thread) CloseHandle(thread);
}

static void start(void) {
    rustcord_load_settings();
    rustcord_start();
    make_changes();
}

BOOL WINAPI DllMain(HINSTANCE library, DWORD reason, void *unused) {
    (void)library, (void)unused;
    if (reason == DLL_PROCESS_ATTACH) start();
    return TRUE;
}
#endif
