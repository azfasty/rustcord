// How RustCord works in Discord for Windows, which starts with it because of launcher.c.
#ifdef _WIN32
#define _GNU_SOURCE
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include "launch.h"
#include "platform.h"

extern IMAGE_DOS_HEADER __ImageBase; // Of this library.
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

static wchar_t library[1024], launcher[1024]; // Where RustCord is.

// Runs the launcher, and waits until it is done unless Discord has to quit first. Returns its status, or -1.
static int run_launcher(const wchar_t *arguments, int waits) {
    STARTUPINFOW info = {.cb = sizeof info};
    PROCESS_INFORMATION out;
    size_t len = wcslen(launcher) + wcslen(arguments) + 8;
    wchar_t *command = calloc(len, sizeof *command);
    DWORD status = 0;
    if (!command) return -1;
    swprintf(command, len, L"\"%ls\" %ls", launcher, arguments);
    int is_started = CreateProcessW(launcher, command, NULL, NULL, FALSE, 0, NULL, NULL, &info, &out);
    free(command);
    if (!is_started) return -1;
    if (waits) WaitForSingleObject(out.hProcess, INFINITE), GetExitCodeProcess(out.hProcess, &status);
    CloseHandle(out.hThread), CloseHandle(out.hProcess);
    return status;
}

int rustcord_update(int is_start) {
    (void)is_start; // The launcher already did it then.
    if (GetFileAttributesW(launcher) == INVALID_FILE_ATTRIBUTES) return NOT_FROM_GITHUB;
    int result = run_launcher(L"--update", 1);
    return result < 0 || result > NOT_FROM_GITHUB ? FAILED : result;
}

void rustcord_restart(void) {
    wchar_t itself[1024] = L"", command[8192], arguments[8300];
    DWORD len = GetEnvironmentVariableW(COMMAND, command, 8192);
    GetModuleFileNameW(NULL, itself, 1023);
    if (!len || len >= 8192) swprintf(command, 8192, L"\"%ls\"", itself);
    swprintf(arguments, 8300, L"--after %lu --run %ls", GetCurrentProcessId(), command);
    if (run_launcher(arguments, 0) < 0) return;
    unlink(rustcord_starting);
    ExitProcess(0);
}

// Discord opens itself again after Ctrl+R or an update. It needs RustCord again then, but the other programs that it opens do not.
static BOOL WINAPI start_program(const wchar_t *program, wchar_t *command, SECURITY_ATTRIBUTES *process, SECURITY_ATTRIBUTES *thread, BOOL gives_handles, DWORD flags, void *environment, const wchar_t *folder, STARTUPINFOW *info, PROCESS_INFORMATION *out) {
    int kind = rustcord_opens_discord(command ? command : program);
    if (kind) unlink(rustcord_starting);
    if (kind == DIRECTLY) {
        BOOL is_started = CreateProcessW(program, command, process, thread, gives_handles, flags | CREATE_SUSPENDED, environment, folder, info, out);
        if (is_started) rustcord_load_into(out->hProcess, library);
        if (is_started && !(flags & CREATE_SUSPENDED)) ResumeThread(out->hThread);
        return is_started;
    }
    if (kind == BY_ITS_UPDATER && GetFileAttributesW(launcher) != INVALID_FILE_ATTRIBUTES) {
        size_t len = wcslen(launcher) + wcslen(command ? command : program) + 16;
        wchar_t *longer = calloc(len, sizeof *longer);
        if (longer) {
            swprintf(longer, len, L"\"%ls\" --run %ls", launcher, command ? command : program);
            BOOL is_started = CreateProcessW(launcher, longer, process, thread, gives_handles, flags, environment, folder, info, out);
            free(longer);
            if (is_started) return TRUE;
        }
    }
    return CreateProcessW(program, command, process, thread, gives_handles, flags, environment, folder, info, out);
}

static void WINAPI quit(UINT status) {
    if (!status) unlink(rustcord_starting);
    ExitProcess(status);
}

// Changes where Discord finds one of the functions of Windows.
static void replace_import(const char *name, void *hook) {
    const char *base = (const char *)discord;
    const IMAGE_NT_HEADERS *headers = (const void *)(base + ((const IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_IMPORT_DESCRIPTOR *from = (const void *)(base + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
    for (; from->Name; from++) {
        const IMAGE_THUNK_DATA *names = (const void *)(base + from->OriginalFirstThunk), *places = (const void *)(base + from->FirstThunk);
        for (; from->OriginalFirstThunk && names->u1.AddressOfData; names++, places++)
            if (!IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal) && !strcmp(((const IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData))->Name, name)) rustcord_write((void *)&places->u1.Function, &hook, sizeof hook);
    }
}

// Discord writes some of its shortcuts again when it starts.
static DWORD WINAPI repair(void *unused) {
    (void)unused;
    Sleep(20000);
    run_launcher(L"--repair", 1);
    return 0;
}

static void start(void) {
    wchar_t *name;
    GetModuleFileNameW((HMODULE)&__ImageBase, library, 1023);
    wcscpy(launcher, library);
    if ((name = wcsrchr(launcher, L'\\')) && name - launcher < 1000) wcscpy(name + 1, L"RustCord.exe");
    if (GetProcAddress(GetModuleHandleW(NULL), "napi_create_function")) return; // The other Discord, which is a web page.
    rustcord_program();
    replace_import("CreateProcessW", start_program);
    replace_import("ExitProcess", quit);
    if (wcsstr(GetCommandLineW(), L"--phoenix-start-after")) return; // This one only waits to open Discord again.
    rustcord_load_settings();
    rustcord_start();
    make_changes();
    HANDLE thread = CreateThread(NULL, 0, repair, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, void *unused) {
    (void)self, (void)unused;
    if (reason == DLL_PROCESS_ATTACH) start();
    return TRUE;
}
#endif
