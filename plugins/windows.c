// How RustCord works in Discord for Windows, which starts with it because of launcher.c.
#ifdef _WIN32
#define _GNU_SOURCE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <winhttp.h>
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
    for (const Part *part = program.parts; part < program.parts + program.count; part++) if ((char *)at + distance >= part->start && (char *)at + distance < part->end) return (void *)(at + distance);
    return NULL; // These bytes were in the middle of an instruction.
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

void *rustcord_last(const void *at, int byte, size_t len) {
    for (const char *p = (const char *)at + len; p-- > (const char *)at;) if (*p == (char)byte) return (void *)p;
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

int rustcord_stat(const char *path, struct rustcord_stat *info) {
    wchar_t *name = wide(path);
    WIN32_FILE_ATTRIBUTE_DATA real;
    int result = name && GetFileAttributesExW(name, GetFileExInfoStandard, &real) ? 0 : -1;
    free(name);
    if (result) return result;
    uint64_t time = ((uint64_t)real.ftLastWriteTime.dwHighDateTime << 32 | real.ftLastWriteTime.dwLowDateTime) - 116444736000000000; // From 1601 to 1970.
    *info = (struct rustcord_stat){real.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? S_IFDIR : S_IFREG, (int64_t)real.nFileSizeHigh << 32 | real.nFileSizeLow, {time / 10000000, time % 10000000 * 100}};
    return 0;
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

int rustcord_remove_folder(const char *path) {
    wchar_t *name = wide(path);
    int result = name && RemoveDirectoryW(name) ? 0 : -1;
    free(name);
    return result;
}

ssize_t rustcord_read_until(char **text, size_t *size, int end, FILE *file) {
    size_t len = 0;
    for (int byte; (byte = fgetc(file)) != EOF;) {
        if (!*text || len + 2 > *size) {
            char *more = realloc(*text, 2 * len + 128);
            if (!more) return -1;
            *text = more, *size = 2 * len + 128;
        }
        (*text)[len++] = byte, (*text)[len] = 0;
        if (byte == end) break;
    }
    return len ? (ssize_t)len : -1;
}

static int by_name(const void *a, const void *b) {
    wchar_t *first = wide((*(struct dirent *const *)a)->d_name), *second = wide((*(struct dirent *const *)b)->d_name);
    int order = first && second ? StrCmpLogicalW(first, second) : 0;
    free(first), free(second);
    return order;
}

int rustcord_list(const char *path, struct dirent ***entries, int (*is_wanted)(const struct dirent *entry)) {
    char all[4100];
    WIN32_FIND_DATAW found;
    int count = 0;
    snprintf(all, sizeof all, "%s\\*", path);
    wchar_t *name = wide(all);
    HANDLE search = name ? FindFirstFileW(name, &found) : INVALID_HANDLE_VALUE;
    free(name);
    if (search == INVALID_HANDLE_VALUE) return -1;
    *entries = NULL;
    do {
        struct dirent *entry = calloc(1, sizeof *entry), **more;
        if (!entry || !WideCharToMultiByte(CP_UTF8, 0, found.cFileName, -1, entry->d_name, sizeof entry->d_name, NULL, NULL) || !is_wanted(entry) || !(more = realloc(*entries, (count + 1) * sizeof *more))) { free(entry); continue; }
        *entries = more, more[count++] = entry;
    } while (FindNextFileW(search, &found));
    FindClose(search);
    if (count) qsort(*entries, count, sizeof **entries, by_name);
    return count;
}

ssize_t rustcord_random(void *at, size_t len) { return BCryptGenRandom(NULL, at, len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) ? -1 : (ssize_t)len; }

int rustcord_download(const char *url, const char *path) {
    wchar_t *address = wide(url), host[256], page[2048];
    URL_COMPONENTS parts = {.dwStructSize = sizeof parts, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = page, .dwUrlPathLength = 2048};
    char temporary[4100], bytes[1 << 14];
    DWORD status = 0, size = sizeof status, len = 0;
    int is_done = 0;
    if (!address || !WinHttpCrackUrl(address, 0, 0, &parts)) { free(address); return -1; }
    free(address);
    HINTERNET session = WinHttpOpen(L"RustCord", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (session) WinHttpSetTimeouts(session, 20000, 20000, 20000, 20000);
    HINTERNET server = session ? WinHttpConnect(session, host, parts.nPort, 0) : NULL;
    HINTERNET request = server ? WinHttpOpenRequest(server, L"GET", page, NULL, NULL, NULL, parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (request && WinHttpSendRequest(request, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(request, NULL) &&
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL) && status == 200) {
        snprintf(temporary, sizeof temporary, "%s.new", path);
        FILE *file = rustcord_open_file(temporary, "w");
        while (file && (is_done = WinHttpReadData(request, bytes, sizeof bytes, &len)) && len) if (fwrite(bytes, 1, len, file) != len) { is_done = 0; break; }
        if (file && fclose(file)) is_done = 0;
        if (file) is_done = is_done && !rustcord_rename(temporary, path);
        if (file && !is_done) rustcord_remove(temporary);
    }
    if (request) WinHttpCloseHandle(request);
    if (server) WinHttpCloseHandle(server);
    if (session) WinHttpCloseHandle(session);
    return is_done ? 0 : -1;
}

static LRESULT CALLBACK on_notification(HWND window, UINT message, WPARAM one, LPARAM two) {
    int what = LOWORD(two);
    if (message == WM_TIMER || (message == WM_APP && (what == NIN_BALLOONUSERCLICK || what == NIN_BALLOONTIMEOUT || what == NIN_BALLOONHIDE))) PostQuitMessage(message == WM_APP && what == NIN_BALLOONUSERCLICK);
    return DefWindowProcW(window, message, one, two);
}

// Windows only shows a notification for a program that has an icon near the clock, so there is one as long as it lasts.
int rustcord_ask(const char *text, const char *button) {
    WNDCLASSW kind = {.lpfnWndProc = on_notification, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"RustCord notification"};
    wchar_t program[1024] = L"", *all = wide(text);
    MSG message = {0};
    (void)button; // The whole notification is one.
    RegisterClassW(&kind); // Fails if it is not the first time, which is fine.
    HWND window = CreateWindowExW(0, kind.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, kind.hInstance, NULL);
    GetModuleFileNameW(NULL, program, 1023);
    NOTIFYICONDATAW icon = {.cbSize = sizeof icon, .hWnd = window, .uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_INFO, .uCallbackMessage = WM_APP,
        .hIcon = ExtractIconW(NULL, program, 0), .szTip = L"RustCord", .szInfoTitle = L"RustCord", .dwInfoFlags = NIIF_USER | NIIF_LARGE_ICON};
    icon.hBalloonIcon = icon.hIcon;
    if (all) lstrcpynW(icon.szInfo, all, sizeof icon.szInfo / sizeof *icon.szInfo);
    free(all);
    if (window && Shell_NotifyIconW(NIM_ADD, &icon)) {
        SetTimer(window, 1, 60000, NULL);
        while (GetMessageW(&message, NULL, 0, 0) > 0) DispatchMessageW(&message);
        Shell_NotifyIconW(NIM_DELETE, &icon);
    }
    if (window) DestroyWindow(window);
    if (icon.hIcon) DestroyIcon(icon.hIcon);
    return message.message == WM_QUIT && message.wParam;
}

static DWORD WINAPI notify(void *text) {
    rustcord_ask(text, NULL);
    free(text);
    return 0;
}

void rustcord_notify(const char *text) {
    HANDLE thread = CreateThread(NULL, 0, notify, strdup(text), 0, NULL);
    if (thread) CloseHandle(thread);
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
