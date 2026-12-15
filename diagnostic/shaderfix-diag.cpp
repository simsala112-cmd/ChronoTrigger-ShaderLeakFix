// Chrono Trigger (Steam, build 11890051) shader-leak fix, DIAGNOSTIC BUILD.
// Same fix as the normal version plus the logging in diag.h. If a file called "ct-nofix.txt" exists
// next to the game, the fix stays off and only the logging runs (to compare with and without it).
//
// Problem: on every area change the game calls cocos2d::GLProgram::createWithFilenames() about
// 136 times with the same two files, then wraps each new program with
// GLProgramState::getOrCreateWithGLProgram(). The engine caches one state per program forever,
// so every compiled program stays alive until the 32-bit process runs out of address space.
//
// Fix: this DLL is loaded as "version.dll" from the game folder (the engine imports three
// functions from it; all 17 exports are forwarded to the real system DLL). At load it redirects
// two entries of the game's import table:
//   * createWithFilenames(vsh, fsh): each distinct file pair is compiled once and shared.
//   * getOrCreateWithGLProgram(program): for a shared program the game gets a private,
//     uncached state (GLProgramState::create), retained once because the game stores these
//     pointers without retaining them. Each sprite therefore keeps its own palette settings.
// Nothing is ever freed by this DLL, so nothing can be freed too early.

#include <windows.h>
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include "diag.h"

// ---------------------------------------------------------------- version.dll forwarding
static const char* const kNames[17] = {
    "GetFileVersionInfoA", "GetFileVersionInfoByHandle", "GetFileVersionInfoExA", "GetFileVersionInfoExW",
    "GetFileVersionInfoSizeA", "GetFileVersionInfoSizeExA", "GetFileVersionInfoSizeExW", "GetFileVersionInfoSizeW",
    "GetFileVersionInfoW", "VerFindFileA", "VerFindFileW", "VerInstallFileA", "VerInstallFileW",
    "VerLanguageNameA", "VerLanguageNameW", "VerQueryValueA", "VerQueryValueW" };
extern "C" FARPROC g_fn[17] = {};
static volatile LONG g_resolved = 0;
static SRWLOCK g_resolveLock = SRWLOCK_INIT;

extern "C" void __cdecl resolve_real() {
    if (g_resolved) return;
    AcquireSRWLockExclusive(&g_resolveLock);
    if (!g_resolved) {
        wchar_t path[MAX_PATH + 16];
        UINT n = GetSystemDirectoryW(path, MAX_PATH);
        lstrcpyW(path + n, L"\\version.dll");
        HMODULE real = LoadLibraryW(path);
        for (int i = 0; real && i < 17; i++) g_fn[i] = GetProcAddress(real, kNames[i]);
        InterlockedExchange(&g_resolved, 1);
    }
    ReleaseSRWLockExclusive(&g_resolveLock);
}

// Arguments stay untouched on the stack; only caller-saved registers are used before the jump.
#define STUB(i, name) \
    extern "C" __declspec(naked) void __cdecl proxy_##name() { \
        __asm { call resolve_real } \
        __asm { jmp dword ptr [g_fn + i * 4] } }
STUB(0, GetFileVersionInfoA) STUB(1, GetFileVersionInfoByHandle) STUB(2, GetFileVersionInfoExA)
STUB(3, GetFileVersionInfoExW) STUB(4, GetFileVersionInfoSizeA) STUB(5, GetFileVersionInfoSizeExA)
STUB(6, GetFileVersionInfoSizeExW) STUB(7, GetFileVersionInfoSizeW) STUB(8, GetFileVersionInfoW)
STUB(9, VerFindFileA) STUB(10, VerFindFileW) STUB(11, VerInstallFileA) STUB(12, VerInstallFileW)
STUB(13, VerLanguageNameA) STUB(14, VerLanguageNameW) STUB(15, VerQueryValueA) STUB(16, VerQueryValueW)

// ---------------------------------------------------------------- logging
// logf() lives in diag.h in this build.

// ---------------------------------------------------------------- the fix
static const char kCreate[] = "?createWithFilenames@GLProgram@cocos2d@@SAPAV12@ABV?$basic_string@DU?$char_traits@D@std@@V?$allocator@D@2@@std@@0@Z";
static const char kGetOrCreate[] = "?getOrCreateWithGLProgram@GLProgramState@cocos2d@@SAPAV12@PAVGLProgram@2@@Z";
static const char kStateCreate[] = "?create@GLProgramState@cocos2d@@SAPAV12@PAVGLProgram@2@@Z";
static const char kRetain[] = "?retain@Ref@cocos2d@@QAEXXZ";
static const char kRtCreate[] = "?create@RenderTexture@cocos2d@@SAPAV12@HH@Z";
static bool g_fixOn = true;

typedef void* (__cdecl* CreateFn)(const void* vsh, const void* fsh);
typedef void* (__cdecl* StateFn)(void* program);
typedef void (__thiscall* RetainFn)(void* self);

static CreateFn o_create = nullptr;
static StateFn o_getOrCreate = nullptr;
static StateFn o_stateCreate = nullptr;
static RetainFn o_retain = nullptr;
static int g_helpers = 0;                     // 0 = not tried, 1 = ok, -1 = unavailable
static SRWLOCK g_lock = SRWLOCK_INIT;
static std::unordered_map<std::string, void*>* g_programs = nullptr;
static std::unordered_set<void*>* g_shared = nullptr;
static unsigned g_reused = 0, g_states = 0;

// MSVC x86 release std::string: 16-byte inline buffer or heap pointer, then size, then capacity.
static bool readStdString(const void* p, std::string& out) {
    const unsigned char* b = (const unsigned char*)p;
    uint32_t len = *(const uint32_t*)(b + 16), cap = *(const uint32_t*)(b + 20);
    if (len > 1024 || cap < len) return false;
    const char* data = cap >= 16 ? *(const char* const*)b : (const char*)b;
    out.assign(data, len);
    return true;
}

static bool helpersReady() {                  // called with g_lock held
    if (g_helpers == 0) {
        HMODULE coco = GetModuleHandleA("libcocos2d.dll");
        o_stateCreate = coco ? (StateFn)GetProcAddress(coco, kStateCreate) : nullptr;
        o_retain = coco ? (RetainFn)GetProcAddress(coco, kRetain) : nullptr;
        g_helpers = (o_stateCreate && o_retain) ? 1 : -1;
        if (g_helpers == 1) {
            g_programs = new std::unordered_map<std::string, void*>();
            g_shared = new std::unordered_set<void*>();
        }
        logf(g_helpers == 1 ? "engine helpers found, fix active" : "engine helpers NOT found, fix disabled");
    }
    return g_helpers == 1;
}

static void* __cdecl hook_createWithFilenames(const void* vsh, const void* fsh) {
    d_logGraphics();
    if (!g_fixOn) return o_create(vsh, fsh);
    std::string key, second;
    bool ok = readStdString(vsh, key) && readStdString(fsh, second);
    if (ok) { key.push_back('|'); key += second; }

    AcquireSRWLockExclusive(&g_lock);
    void* result = nullptr;
    if (ok && helpersReady()) {
        auto it = g_programs->find(key);
        if (it != g_programs->end()) {
            result = it->second;
            if ((++g_reused % 20000) == 0) logf("%u shader compiles avoided, %u private states handed out", g_reused, g_states);
        } else {
            result = o_create(vsh, fsh);
            if (result) {
                o_retain(result);             // the shared program lives for the whole session
                (*g_programs)[key] = result;
                g_shared->insert(result);
                logf("compiled and now sharing: %s", key.c_str());
            }
        }
        ReleaseSRWLockExclusive(&g_lock);
        return result;
    }
    ReleaseSRWLockExclusive(&g_lock);
    return o_create(vsh, fsh);
}

static void* __cdecl hook_getOrCreateWithGLProgram(void* program) {
    if (!g_fixOn) return o_getOrCreate(program);
    AcquireSRWLockExclusive(&g_lock);
    bool shared = g_helpers == 1 && g_shared->count(program) != 0;
    ReleaseSRWLockExclusive(&g_lock);
    if (shared) {
        void* state = o_stateCreate(program);
        if (state) {
            o_retain(state);                  // the game keeps this pointer without retaining it
            InterlockedIncrement((volatile LONG*)&g_states);
            return state;
        }
    }
    return o_getOrCreate(program);
}

static bool patchImports() {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    auto dos = (IMAGE_DOS_HEADER*)base;
    auto nt = (IMAGE_NT_HEADERS32*)(base + dos->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return false;
    void** slotCreate = nullptr; void** slotState = nullptr; void** slotRt = nullptr;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; d++) {
        if (_stricmp((const char*)(base + d->Name), "libcocos2d.dll") != 0 || !d->OriginalFirstThunk) continue;
        auto names = (IMAGE_THUNK_DATA32*)(base + d->OriginalFirstThunk);
        auto slots = (void**)(base + d->FirstThunk);
        for (int i = 0; names[i].u1.AddressOfData; i++) {
            if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32) continue;
            const char* name = ((IMAGE_IMPORT_BY_NAME*)(base + names[i].u1.AddressOfData))->Name;
            if (!strcmp(name, kCreate)) slotCreate = &slots[i];
            else if (!strcmp(name, kGetOrCreate)) slotState = &slots[i];
            else if (!strcmp(name, kRtCreate)) slotRt = &slots[i];
        }
    }
    if (!slotCreate || !slotState) return false;   // different build: leave the game untouched
    o_create = (CreateFn)*slotCreate;
    o_getOrCreate = (StateFn)*slotState;
    DWORD old;
    void** lo = slotCreate < slotState ? slotCreate : slotState;
    void** hi = slotCreate < slotState ? slotState : slotCreate;
    SIZE_T span = (BYTE*)(hi + 1) - (BYTE*)lo;
    if (!VirtualProtect(lo, span, PAGE_READWRITE, &old)) return false;
    *slotCreate = (void*)hook_createWithFilenames;
    *slotState = (void*)hook_getOrCreateWithGLProgram;
    VirtualProtect(lo, span, old, &old);
    if (slotRt && VirtualProtect(slotRt, sizeof(void*), PAGE_READWRITE, &old)) {   // observe only
        o_rtCreate = (RtCreateFn)*slotRt;
        *slotRt = (void*)hook_rtCreate;
        VirtualProtect(slotRt, sizeof(void*), old, &old);
    }
    return true;
}

static bool g_isGame = false;

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(self);
        char exe[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);
        const char* leaf = strrchr(exe, '\\');
        leaf = leaf ? leaf + 1 : exe;
        if (_stricmp(leaf, "Chrono Trigger.exe") == 0) {
            g_isGame = true;
            d_open();
            d_start();
            lstrcpynA(exe + (leaf - exe), "ct-nofix.txt", (int)(MAX_PATH - (leaf - exe)));
            g_fixOn = GetFileAttributesA(exe) == INVALID_FILE_ATTRIBUTES;
            logf(patchImports() ? "loaded, import table redirected" : "loaded, imports not found: game left untouched");
            logf(g_fixOn ? "shader fix: ON" : "shader fix: OFF (ct-nofix.txt found), logging only");
        }
    } else if (reason == DLL_PROCESS_DETACH && g_isGame) {
        d_stop();
    }
    return TRUE;
}
