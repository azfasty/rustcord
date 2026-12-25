// RustCord.exe: installs RustCord on Windows, opens Discord with it, and keeps it up to date. Discord's own files do not
// change: its shortcuts open this program instead.
//   RustCord.exe                          installs, or removes if it is there
//   RustCord.exe --run COMMAND            runs the command that opens Discord, with RustCord inside
//   RustCord.exe --after ID --run COMMAND does it once a program is gone
//   RustCord.exe --update                 returns the numbers of update.sh
//   RustCord.exe --repair                 takes the shortcuts again that Discord wrote since
//   RustCord.exe --remove                 gives them back
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include "../plugins/launch.h"
#include "../plugins/rustcord.h"

#ifndef RELEASES
#define RELEASES "https://github.com/azfasty/rustcord/releases/latest/download/"
#endif
#define UNINSTALL L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RustCord"
enum { LONGEST = 32768 };

static wchar_t itself[1024], folder[1024], installed[1024]; // This program, where RustCord is, and this program there.

static int ask(const wchar_t *text, UINT kind) { return MessageBoxW(NULL, text, L"RustCord", kind | MB_SETFOREGROUND); }

static wchar_t *in_folder(wchar_t path[1024], const wchar_t *name) { swprintf(path, 1024, L"%ls\\%ls", folder, name); return path; }
static char *narrow(char path[3072], const wchar_t *name) { WideCharToMultiByte(CP_UTF8, 0, name, -1, path, 3072, NULL, NULL); return path; }
static int exists(const wchar_t *path) { return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; }

// Windows does not replace a file that a program uses, but it can get another name.
static int replace(const wchar_t *new_file, const wchar_t *file) {
    wchar_t old[1024];
    swprintf(old, 1024, L"%ls.%llx.old", file, (unsigned long long)GetTickCount64());
    int had = MoveFileExW(file, old, 0);
    if (MoveFileExW(new_file, file, 0)) return 1;
    if (had) MoveFileExW(old, file, 0);
    return 0;
}

static void remove_old_files(void) {
    wchar_t path[1024];
    WIN32_FIND_DATAW found;
    HANDLE search = FindFirstFileW(in_folder(path, L"*.old"), &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do DeleteFileW(in_folder(path, found.cFileName)); while (FindNextFileW(search, &found)); // Fails while a program uses it.
    FindClose(search);
}

static int read_text(const wchar_t *path, char *text, DWORD size) {
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    DWORD len = 0;
    if (file == INVALID_HANDLE_VALUE || !ReadFile(file, text, size - 1, &len, NULL)) len = 0;
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    text[len] = 0;
    return len;
}

static int write_text(const wchar_t *path, const char *text) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    DWORD len = strlen(text), done = 0;
    if (file == INVALID_HANDLE_VALUE) return 0;
    int works = WriteFile(file, text, len, &done, NULL) && done == len;
    CloseHandle(file);
    return works;
}

// The SHA-256 of a file, as text.
static int hash(const wchar_t *path, char text[65]) {
    unsigned char bytes[1 << 14], out[32];
    BCRYPT_HASH_HANDLE state = NULL;
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    DWORD len = 0;
    *text = 0;
    if (file == INVALID_HANDLE_VALUE) return 0;
    int works = !BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &state, NULL, 0, NULL, 0, 0);
    while (works && (works = ReadFile(file, bytes, sizeof bytes, &len, NULL)) && len) works = !BCryptHashData(state, bytes, len, 0);
    works = works && !BCryptFinishHash(state, out, sizeof out, 0);
    if (state) BCryptDestroyHash(state);
    CloseHandle(file);
    for (int i = 0; works && i < 32; i++) snprintf(text + 2 * i, 3, "%02x", out[i]);
    return works;
}

// The release has a file named version: the commit on its first line, then the SHA-256 and the name of each file.
static int update_files(int seconds) {
    static const char *const names[] = {"rustcord.dll", "RustCord.exe"};
    wchar_t path[1024], new_path[2][1024] = {0}, file[2][1024];
    char installed_version[64], text[1024], address[512], utf8[3072], sum[65];
    int is_new[2] = {0};
    if (!read_text(in_folder(path, L"version"), installed_version, sizeof installed_version)) return NOT_FROM_GITHUB;
    if (rustcord_fetch(RELEASES "version", narrow(utf8, in_folder(path, L"version.new")), seconds)) return UNREACHABLE;
    read_text(path, text, sizeof text);
    size_t len = strspn(text, "0123456789abcdef");
    if (len != 40 || text[len] != '\n') { DeleteFileW(path); return UNREACHABLE; } // The page of a network that asks to log in, for example.
    if (!strncmp(text, installed_version, len)) { DeleteFileW(path); return UP_TO_DATE; }
    int works = 1;
    for (int i = 0; works && i < 2; i++) {
        const char *at = strstr(text, names[i]);
        wchar_t *name = rustcord_wide(names[i]);
        in_folder(file[i], name), swprintf(new_path[i], 1024, L"%ls.new", file[i]);
        free(name);
        if (!(works = at && at - text >= 66)) break;
        if (hash(file[i], sum) && !strncmp(sum, at - 66, 64)) continue;
        snprintf(address, sizeof address, RELEASES "%s", names[i]);
        works = is_new[i] = !rustcord_fetch(address, narrow(utf8, new_path[i]), 20) && hash(new_path[i], sum) && !strncmp(sum, at - 66, 64);
    }
    for (int i = 0; works && i < 2; i++) if (is_new[i]) works = replace(new_path[i], file[i]);
    for (int i = 0; i < 2; i++) DeleteFileW(new_path[i]); // The ones that could not be used.
    text[len] = 0;
    works = works && write_text(in_folder(path, L"version"), text);
    DeleteFileW(in_folder(path, L"version.new"));
    return !works ? FAILED : is_new[0] || is_new[1] ? UPDATED : UP_TO_DATE;
}

// At the start, Discord waits for it: at most once an hour, and not for long.
static int update(int is_start) {
    wchar_t path[1024];
    WIN32_FILE_ATTRIBUTE_DATA last;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    if (is_start && GetFileAttributesExW(in_folder(path, L"checked"), GetFileExInfoStandard, &last)) {
        uint64_t from = (uint64_t)last.ftLastWriteTime.dwHighDateTime << 32 | last.ftLastWriteTime.dwLowDateTime, to = (uint64_t)now.dwHighDateTime << 32 | now.dwLowDateTime;
        if (to >= from && to - from < UINT64_C(36000000000)) return UP_TO_DATE;
    }
    HANDLE only_one = CreateMutexW(NULL, FALSE, L"RustCord update");
    if (!only_one || WaitForSingleObject(only_one, is_start ? 3000 : 60000) == WAIT_TIMEOUT) return UNREACHABLE;
    write_text(in_folder(path, L"checked"), "");
    remove_old_files();
    int result = update_files(is_start ? 3 : 20);
    ReleaseMutex(only_one);
    CloseHandle(only_one);
    return result;
}

static int finish(PROCESS_INFORMATION *program, int waits) {
    DWORD status = 0;
    if (waits) WaitForSingleObject(program->hProcess, INFINITE), GetExitCodeProcess(program->hProcess, &status);
    CloseHandle(program->hThread), CloseHandle(program->hProcess);
    return status;
}

// A program that a debugger left may be preparing itself, which nothing should interrupt. So it goes in a circle where its
// own code starts, until the library is there.
static void load_at_first_code(HANDLE program, HANDLE thread, unsigned char *code, const unsigned char bytes[2], const wchar_t *library) {
    CONTEXT context __attribute__((aligned(16))) = {.ContextFlags = CONTEXT_CONTROL};
    DWORD before;
    int is_there = 0;
    for (int i = 0; i < 6000 && !is_there && WaitForSingleObject(program, 5) == WAIT_TIMEOUT; i++) {
        SuspendThread(thread);
        is_there = GetThreadContext(thread, &context) && context.Rip == (uintptr_t)code;
        if (!is_there) ResumeThread(thread);
    }
    VirtualProtectEx(program, code, 2, PAGE_EXECUTE_READWRITE, &before);
    WriteProcessMemory(program, code, bytes, 2, NULL);
    VirtualProtectEx(program, code, 2, before, &before);
    FlushInstructionCache(program, code, 2);
    if (!is_there) return;
    rustcord_load_into(program, library);
    ResumeThread(thread);
}

// Discord's updater starts it, so this waits for the new program as a debugger does, and leaves it before it runs.
static int follow(PROCESS_INFORMATION *updater, const wchar_t *library) {
    DEBUG_EVENT event;
    int count = 0;
    DebugSetProcessKillOnExit(FALSE);
    while (WaitForDebugEvent(&event, INFINITE)) {
        DWORD answer = DBG_CONTINUE, code = event.u.Exception.ExceptionRecord.ExceptionCode;
        if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT && code != EXCEPTION_BREAKPOINT && code != 0x4000001f) answer = DBG_EXCEPTION_NOT_HANDLED; // The second one is a breakpoint of a program of 32 bits.
        if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT && event.u.LoadDll.hFile) CloseHandle(event.u.LoadDll.hFile);
        if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
            wchar_t name[1024], command[1100];
            unsigned char bytes[2], *code = event.u.CreateProcessInfo.lpBaseOfImage;
            DWORD len = 1024, before, first;
            HANDLE program = OpenProcess(PROCESS_ALL_ACCESS, FALSE, event.dwProcessId), thread = OpenThread(THREAD_ALL_ACCESS, FALSE, event.dwThreadId);
            if (event.u.CreateProcessInfo.hFile) CloseHandle(event.u.CreateProcessInfo.hFile);
            count++;
            if (program && thread && QueryFullProcessImageNameW(program, 0, name, &len) && swprintf(command, 1100, L"\"%ls\"", name) > 0 && rustcord_opens_discord(command) == DIRECTLY &&
                (first = rustcord_first_code(program)) && ReadProcessMemory(program, code + first, bytes, 2, NULL) && VirtualProtectEx(program, code + first, 2, PAGE_EXECUTE_READWRITE, &before)) {
                WriteProcessMemory(program, code + first, "\xeb\xfe", 2, NULL);
                VirtualProtectEx(program, code + first, 2, before, &before);
                ContinueDebugEvent(event.dwProcessId, event.dwThreadId, DBG_CONTINUE);
                DebugActiveProcessStop(event.dwProcessId);
                load_at_first_code(program, thread, code + first, bytes, library);
                CloseHandle(thread), CloseHandle(program);
                if (!--count) break;
                continue;
            }
            if (thread) CloseHandle(thread);
            if (program) CloseHandle(program);
        }
        int is_over = event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT && !--count;
        ContinueDebugEvent(event.dwProcessId, event.dwThreadId, answer);
        if (is_over) break;
    }
    return finish(updater, 1);
}

static int run(wchar_t *command) {
    wchar_t library[1024];
    STARTUPINFOW info = {.cb = sizeof info};
    PROCESS_INFORMATION out;
    int kind = rustcord_opens_discord(command), has_library = exists(in_folder(library, L"rustcord.dll"));
    GetStartupInfoW(&info);
    info.lpReserved = NULL, info.cbReserved2 = 0, info.lpReserved2 = NULL;
    SetEnvironmentVariableW(COMMAND, command);
    if (kind == BY_ITS_UPDATER) SetEnvironmentVariableW(L"_NO_DEBUG_HEAP", L"1"); // Memory is slower in what a debugger opens.
    if (!CreateProcessW(NULL, command, NULL, NULL, TRUE, !has_library || !kind ? 0 : kind == DIRECTLY ? CREATE_SUSPENDED : DEBUG_PROCESS, NULL, NULL, &info, &out)) {
        ask(L"Discord could not be opened. If you moved or removed it, install RustCord again.", MB_ICONERROR);
        return 1;
    }
    if (!has_library || !kind) return finish(&out, !kind);
    if (kind == BY_ITS_UPDATER) return follow(&out, library);
    rustcord_load_into(out.hProcess, library);
    ResumeThread(out.hThread);
    return finish(&out, 0);
}

// Changes a command so that it goes through this program, or gives back what it was. Returns 0 if there is nothing to change.
static int change_command(wchar_t *command, int gives_back) {
    static wchar_t longer[LONGEST + 1100];
    wchar_t start[1100];
    int len = swprintf(start, 1100, L"\"%ls\" --run ", installed);
    if (gives_back) {
        if (_wcsnicmp(command, start, len)) return 0;
        memmove(command, command + len, (wcslen(command + len) + 1) * sizeof *command);
        return 1;
    }
    if (!rustcord_opens_discord(command) || wcslen(command) + len >= LONGEST) return 0;
    swprintf(longer, LONGEST + 1100, L"%ls%ls", start, command);
    wcscpy(command, longer);
    return 1;
}

static int change_value(HKEY key, const wchar_t *name, int gives_back) {
    static wchar_t command[LONGEST + 1];
    DWORD size = LONGEST * sizeof *command, kind = 0;
    if (RegQueryValueExW(key, name, NULL, &kind, (BYTE *)command, &size) || (kind != REG_SZ && kind != REG_EXPAND_SZ)) return 0;
    command[size / sizeof *command] = 0;
    return change_command(command, gives_back) && !RegSetValueExW(key, name, 0, kind, (const BYTE *)command, (wcslen(command) + 1) * sizeof *command);
}

// What opens Discord when the computer starts, and the links that do.
static void change_registry(int gives_back) {
    wchar_t name[512], path[600];
    HKEY key, command;
    if (!RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ | KEY_WRITE, &key)) {
        for (DWORD i = 0, len; len = 512, !RegEnumValueW(key, i, name, &len, NULL, NULL, NULL, NULL); i++) change_value(key, name, gives_back);
        RegCloseKey(key);
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Classes", 0, KEY_READ, &key)) return;
    for (DWORD i = 0, len; len = 512, !RegEnumKeyExW(key, i, name, &len, NULL, NULL, NULL, NULL); i++) {
        if (_wcsnicmp(name, L"discord", 7)) continue;
        swprintf(path, 600, L"%ls\\shell\\open\\command", name);
        if (RegOpenKeyExW(key, path, 0, KEY_READ | KEY_WRITE, &command)) continue;
        change_value(command, NULL, gives_back);
        RegCloseKey(command);
    }
    RegCloseKey(key);
}

static int change_shortcut(const wchar_t *path, int gives_back) {
    static wchar_t command[LONGEST + 1];
    wchar_t program[1024] = L"", arguments[4096] = L"", icon[1024] = L"";
    IShellLinkW *shortcut = NULL;
    IPersistFile *file = NULL;
    int icon_index = 0, is_changed = 0;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&shortcut))) return 0;
    if (SUCCEEDED(IShellLinkW_QueryInterface(shortcut, &IID_IPersistFile, (void **)&file)) && SUCCEEDED(IPersistFile_Load(file, path, STGM_READWRITE))) {
        IShellLinkW_GetPath(shortcut, program, 1024, NULL, SLGP_RAWPATH);
        IShellLinkW_GetArguments(shortcut, arguments, 4096);
        IShellLinkW_GetIconLocation(shortcut, icon, 1024, &icon_index);
        swprintf(command, LONGEST, *arguments ? L"\"%ls\" %ls" : L"\"%ls\"", program, arguments);
        if (*program && change_command(command, gives_back)) {
            const wchar_t *end = wcschr(command + 1, L'"');
            size_t len = end ? (size_t)(end - command - 1) : 0;
            if (len && len < 1024) {
                if (!*icon) IShellLinkW_SetIconLocation(shortcut, program, 0); // It is the one of the program otherwise.
                wmemcpy(program, command + 1, len), program[len] = 0;
                IShellLinkW_SetPath(shortcut, program);
                IShellLinkW_SetArguments(shortcut, end[1] ? end + 2 : L"");
                is_changed = SUCCEEDED(IPersistFile_Save(file, path, TRUE));
            }
        }
    }
    if (file) IPersistFile_Release(file);
    IShellLinkW_Release(shortcut);
    return is_changed;
}

static int change_folder(const wchar_t *path, int depth, int gives_back) {
    wchar_t name[1024];
    WIN32_FIND_DATAW found;
    int count = 0;
    swprintf(name, 1024, L"%ls\\*", path);
    HANDLE search = FindFirstFileW(name, &found);
    if (search == INVALID_HANDLE_VALUE) return 0;
    do {
        const wchar_t *end = wcsrchr(found.cFileName, L'.');
        if (found.cFileName[0] == L'.' || wcslen(path) + wcslen(found.cFileName) > 1000) continue;
        swprintf(name, 1024, L"%ls\\%ls", path, found.cFileName);
        if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) count += depth ? change_folder(name, depth - 1, gives_back) : 0;
        else if (end && !_wcsicmp(end, L".lnk")) count += change_shortcut(name, gives_back);
    } while (FindNextFileW(search, &found));
    FindClose(search);
    return count;
}

// Returns how many shortcuts changed.
static int change_everything(int gives_back) {
    static const int folders[] = {CSIDL_PROGRAMS, CSIDL_DESKTOPDIRECTORY, CSIDL_APPDATA};
    wchar_t path[1024];
    int count = 0;
    for (int i = 0; i < 3; i++) {
        if (FAILED(SHGetFolderPathW(NULL, folders[i], NULL, SHGFP_TYPE_CURRENT, path))) continue;
        if (folders[i] == CSIDL_APPDATA) wcscat(path, L"\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar");
        count += change_folder(path, folders[i] == CSIDL_PROGRAMS ? 2 : 0, gives_back);
    }
    change_registry(gives_back);
    return count;
}

static void write_entry(void) {
    wchar_t text[1100];
    HKEY key;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL, 0, NULL, 0, KEY_WRITE, NULL, &key, NULL)) return;
    swprintf(text, 1100, L"\"%ls\" --remove", installed);
    RegSetValueExW(key, L"DisplayName", 0, REG_SZ, (const BYTE *)L"RustCord", sizeof L"RustCord");
    RegSetValueExW(key, L"DisplayIcon", 0, REG_SZ, (const BYTE *)installed, (wcslen(installed) + 1) * sizeof *installed);
    RegSetValueExW(key, L"UninstallString", 0, REG_SZ, (const BYTE *)text, (wcslen(text) + 1) * sizeof *text);
    RegSetValueExW(key, L"NoModify", 0, REG_DWORD, (const BYTE *)&(DWORD){1}, sizeof(DWORD));
    RegSetValueExW(key, L"NoRepair", 0, REG_DWORD, (const BYTE *)&(DWORD){1}, sizeof(DWORD));
    RegCloseKey(key);
}

static int install(void) {
    wchar_t path[1024], own_library[1024], new_file[1024];
    CreateDirectoryW(folder, NULL);
    remove_old_files();
    if (_wcsicmp(itself, installed)) {
        in_folder(new_file, L"RustCord.exe.new");
        int is_copied = CopyFileW(itself, new_file, FALSE);
        DeleteFileW(in_folder(path, L"RustCord.exe.new:Zone.Identifier")); // Windows already asked about this download, once is enough.
        if (!is_copied || !replace(new_file, installed)) return ask(L"RustCord could not be copied to your computer.", MB_ICONERROR), 1;
    }
    // Someone who compiled RustCord has the library next to this program. That one never updates itself.
    wcscpy(own_library, itself);
    wcscpy(wcsrchr(own_library, L'\\') + 1, L"rustcord.dll");
    if (_wcsicmp(itself, installed) && exists(own_library)) {
        in_folder(new_file, L"rustcord.dll.new");
        if (!CopyFileW(own_library, new_file, FALSE) || !replace(new_file, in_folder(path, L"rustcord.dll"))) return ask(L"RustCord could not be copied to your computer.", MB_ICONERROR), 1;
        write_text(in_folder(path, L"version"), "");
    } else {
        write_text(in_folder(path, L"version"), "new");
        int result = update(0);
        if (result != UPDATED && result != UP_TO_DATE) return ask(result == UNREACHABLE ? L"GitHub did not answer. Try again later." : L"RustCord could not be downloaded. Try again later.", MB_ICONERROR), 1;
    }
    write_entry();
    if (!change_everything(0) && !change_everything(1)) return ask(L"RustCord did not find a Discord shortcut in the Start menu, on the desktop or on the taskbar. Install Discord, then open this again.", MB_ICONWARNING), 1;
    change_everything(0);
    ask(L"RustCord is installed. Quit Discord if it is open, also next to the clock, then start it as you always do.\n\nTo remove RustCord, open this again, or use the apps page of the Windows settings.", MB_ICONINFORMATION);
    return 0;
}

static int remove_it(void) {
    wchar_t path[1024], temporary[1024], other[1024];
    WIN32_FIND_DATAW found;
    int count = 0;
    change_everything(1);
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL);
    GetTempPathW(900, temporary);
    HANDLE search = FindFirstFileW(in_folder(path, L"*"), &found);
    if (search != INVALID_HANDLE_VALUE) {
        do {
            if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || DeleteFileW(in_folder(path, found.cFileName))) continue;
            swprintf(other, 1024, L"%lsrustcord-%llx-%d.old", temporary, (unsigned long long)GetTickCount64(), count++); // A program uses it, such as this one.
            MoveFileExW(path, other, 0);
        } while (FindNextFileW(search, &found));
        FindClose(search);
    }
    RemoveDirectoryW(folder);
    ask(L"RustCord is removed. Restart Discord.\n\nYour settings, QuickCSS and presets are still in %APPDATA%\\rustcord.", MB_ICONINFORMATION);
    return 0;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE before, wchar_t *arguments, int show) {
    (void)instance, (void)before, (void)show;
    wchar_t local[900], *command = wcsstr(arguments, L"--run ");
    if (!GetModuleFileNameW(NULL, itself, 1000) || FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, local))) return 1;
    swprintf(folder, 1024, L"%ls\\RustCord", local);
    in_folder(installed, L"RustCord.exe");
    if (!wcsncmp(arguments, L"--after ", 8)) {
        HANDLE program = OpenProcess(SYNCHRONIZE, FALSE, wcstoul(arguments + 8, NULL, 10));
        if (program) WaitForSingleObject(program, 30000), CloseHandle(program);
    }
    if (command) {
        update(1);
        return run(command + 6);
    }
    if (!wcscmp(arguments, L"--update")) return update(0);
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (!wcscmp(arguments, L"--repair")) return change_everything(0), 0;
    if (!wcscmp(arguments, L"--remove")) return ask(L"Remove RustCord from Discord?", MB_YESNO | MB_ICONQUESTION) == IDYES ? remove_it() : 1;
    if (!_wcsicmp(itself, installed)) return ask(L"RustCord is installed. Do you want to remove it?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES ? remove_it() : 0;
    if (exists(installed)) {
        int answer = ask(L"RustCord is already installed. Yes installs it again, and No removes it.", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (answer != IDYES) return answer == IDNO ? remove_it() : 0;
    } else if (ask(L"RustCord adds plugins to the new Discord. Do you want to install it?\n\nIt is not made by Discord, and using it may get your account banned.", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
    return install();
}
