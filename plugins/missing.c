// What Windows does not have, or does in its own way: files, downloads and notifications. launcher.c uses it too.
#ifdef _WIN32
#define _GNU_SOURCE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <winhttp.h>
#include "launch.h"
#include "rustcord.h"
#undef stat
#undef fputs
#undef fputc
#undef fwrite
#undef fprintf
#undef ftell
#undef fclose
#undef fopen
#undef rename

wchar_t *rustcord_wide(const char *text) {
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
    wchar_t *name = rustcord_wide(path), how[8] = L"";
    for (int i = 0; mode[i] && i < 5; i++) how[i] = strchr(mode, 'x') && mode[i] == 'a' ? L'w' : mode[i], how[i + 1] = L'b';
    FILE *file = name ? _wfopen(name, how) : NULL;
    free(name);
    return file;
}

int rustcord_stat(const char *path, struct rustcord_stat *info) {
    wchar_t *name = rustcord_wide(path);
    WIN32_FILE_ATTRIBUTE_DATA real;
    int result = name && GetFileAttributesExW(name, GetFileExInfoStandard, &real) ? 0 : -1;
    free(name);
    if (result) return result;
    uint64_t time = ((uint64_t)real.ftLastWriteTime.dwHighDateTime << 32 | real.ftLastWriteTime.dwLowDateTime) - 116444736000000000; // From 1601 to 1970.
    *info = (struct rustcord_stat){real.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? S_IFDIR : S_IFREG, (int64_t)real.nFileSizeHigh << 32 | real.nFileSizeLow, {time / 10000000, time % 10000000 * 100}};
    return 0;
}

int rustcord_remove(const char *path) {
    wchar_t *name = rustcord_wide(path);
    int result = name && DeleteFileW(name) ? 0 : -1;
    free(name);
    return result;
}

int rustcord_rename(const char *from, const char *to) {
    wchar_t *before = rustcord_wide(from), *after = rustcord_wide(to);
    int result = before && after && MoveFileExW(before, after, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
    free(before), free(after);
    return result;
}

int rustcord_make_folder(const char *path) {
    wchar_t *name = rustcord_wide(path);
    int result = name && CreateDirectoryW(name, NULL) ? 0 : -1;
    free(name);
    return result;
}

int rustcord_exists(const char *path) {
    wchar_t *name = rustcord_wide(path);
    int result = name && GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES ? 0 : -1;
    free(name);
    return result;
}

int rustcord_remove_folder(const char *path) {
    wchar_t *name = rustcord_wide(path);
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
    wchar_t *first = rustcord_wide((*(struct dirent *const *)a)->d_name), *second = rustcord_wide((*(struct dirent *const *)b)->d_name);
    int order = first && second ? StrCmpLogicalW(first, second) : 0;
    free(first), free(second);
    return order;
}

int rustcord_list(const char *path, struct dirent ***entries, int (*is_wanted)(const struct dirent *entry)) {
    char all[4100];
    WIN32_FIND_DATAW found;
    int count = 0;
    snprintf(all, sizeof all, "%s\\*", path);
    wchar_t *name = rustcord_wide(all);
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

int rustcord_fetch(const char *url, const char *path, int seconds) {
    wchar_t *address = rustcord_wide(url), host[256], page[2048];
    URL_COMPONENTS parts = {.dwStructSize = sizeof parts, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = page, .dwUrlPathLength = 2048};
    char temporary[4100], bytes[1 << 14];
    DWORD status = 0, size = sizeof status, len = 0;
    int is_done = 0;
    if (!address || !WinHttpCrackUrl(address, 0, 0, &parts)) { free(address); return -1; }
    free(address);
    HINTERNET session = WinHttpOpen(L"RustCord", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (session) WinHttpSetTimeouts(session, seconds * 1000, seconds * 1000, seconds * 1000, seconds * 1000);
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

int rustcord_download(const char *url, const char *path) { return rustcord_fetch(url, path, 20); }

static LRESULT CALLBACK on_notification(HWND window, UINT message, WPARAM one, LPARAM two) {
    int what = LOWORD(two);
    if (message == WM_TIMER || (message == WM_APP && (what == NIN_BALLOONUSERCLICK || what == NIN_BALLOONTIMEOUT || what == NIN_BALLOONHIDE))) PostQuitMessage(message == WM_APP && what == NIN_BALLOONUSERCLICK);
    return DefWindowProcW(window, message, one, two);
}

// Windows only shows a notification for a program that has an icon near the clock, so there is one as long as it lasts.
int rustcord_ask(const char *text, const char *button) {
    WNDCLASSW kind = {.lpfnWndProc = on_notification, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"RustCord notification"};
    wchar_t program[1024] = L"", *all = rustcord_wide(text);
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
    HANDLE thread = CreateThread(NULL, 0, open_what, rustcord_wide(what), 0, NULL);
    if (thread) CloseHandle(thread);
}

static int is_discord(const wchar_t *name, size_t len) {
    static const wchar_t *const names[] = {L"Discord", L"DiscordPTB", L"DiscordCanary", L"DiscordDevelopment"};
    if (len > 4 && !_wcsnicmp(name + len - 4, L".exe", 4)) len -= 4;
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (wcslen(names[i]) == len && !_wcsnicmp(name, names[i], len)) return 1;
    return 0;
}

// What a command opens: its file name, and what Discord's updater is told to start.
int rustcord_opens_discord(const wchar_t *command) {
    int is_quoted = *command == L'"';
    size_t len = is_quoted ? wcscspn(++command, L"\"") : wcscspn(command, L" ");
    const wchar_t *end = command + len, *name = end, *next = StrStrIW(end, L"--processStart");
    while (name > command && name[-1] != L'\\' && name[-1] != L'/') name--;
    if (StrStrIW(end, L"--type=") || StrStrIW(end, L"--uninstall")) return 0; // A part of its browser, or its uninstaller.
    if (is_discord(name, end - name)) return DIRECTLY;
    if (_wcsnicmp(name, L"update.exe", 10) || !next) return 0;
    next += wcscspn(next, L" =");
    while (*next && wcschr(L" =\"", *next)) next++;
    return is_discord(next, wcscspn(next, L" \"")) ? BY_ITS_UPDATER : 0;
}

// Where the code of a program for x64 starts, from the beginning of its file, or 0 for another kind of program.
unsigned rustcord_first_code(void *process) {
    wchar_t path[1024];
    unsigned char start[4096] = {0};
    DWORD len = 1024, offset;
    HANDLE file = QueryFullProcessImageNameW(process, 0, path, &len) ? CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL) : INVALID_HANDLE_VALUE;
    if (file == INVALID_HANDLE_VALUE) return 0;
    if (!ReadFile(file, start, sizeof start, &len, NULL)) len = 0;
    CloseHandle(file);
    offset = ((const IMAGE_DOS_HEADER *)start)->e_lfanew;
    const IMAGE_NT_HEADERS64 *headers = (const void *)(start + offset);
    return offset <= sizeof start - sizeof *headers && headers->Signature == IMAGE_NT_SIGNATURE && headers->FileHeader.Machine == IMAGE_FILE_MACHINE_AMD64 ? headers->OptionalHeader.AddressOfEntryPoint : 0;
}

// The first thread that runs in a new program prepares it, so this works before the program itself starts. Windows has
// kernel32 at the same place in all programs.
void rustcord_load_into(void *process, const wchar_t *library) {
    if (!rustcord_first_code(process)) return;
    size_t size = (wcslen(library) + 1) * sizeof *library;
    void *path = VirtualAllocEx(process, NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    HANDLE thread = NULL;
    if (path && WriteProcessMemory(process, path, library, size, NULL)) thread = CreateRemoteThread(process, NULL, 0, (LPTHREAD_START_ROUTINE)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW"), path, 0, NULL);
    if (thread) WaitForSingleObject(thread, 30000), CloseHandle(thread);
}
#endif
