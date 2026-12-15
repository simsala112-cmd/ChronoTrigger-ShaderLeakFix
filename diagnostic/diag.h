// Diagnostics for the Chrono Trigger shader-leak fix.
//
// Writes %TEMP%\ct-shaderfix-diag.log. Nothing is sent anywhere. Only file NAMES of loaded
// modules are written, never folders, so the log does not contain the Windows user name.
// Everything here only observes: no allocation result, exception or return value is changed.
#pragma once
#include <windows.h>
#include <psapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------- log file (opened once, plain Win32 writes)
static HANDLE d_file = INVALID_HANDLE_VALUE;

static void d_open() {
    char path[MAX_PATH + 32];
    DWORD n = GetTempPathA(MAX_PATH, path);
    if (!n || n > MAX_PATH) return;
    lstrcatA(path, "ct-shaderfix-diag.log");
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExA(path, GetFileExInfoStandard, &a) && a.nFileSizeLow > 2 * 1024 * 1024) DeleteFileA(path);
    d_file = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

static void d_vwrite(char* buf, int cap, const char* fmt, va_list ap) {
    if (d_file == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME t; GetLocalTime(&t);
    int n = _snprintf_s(buf, cap, _TRUNCATE, "%04d-%02d-%02d %02d:%02d:%02d ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    int m = _vsnprintf_s(buf + n, cap - n - 2, _TRUNCATE, fmt, ap);
    n = m < 0 ? (int)strlen(buf) : n + m;
    buf[n++] = '\r'; buf[n++] = '\n';
    DWORD w; WriteFile(d_file, buf, n, &w, nullptr);
}

static void logf(const char* fmt, ...) {
    char buf[700];
    va_list ap; va_start(ap, fmt); d_vwrite(buf, sizeof buf, fmt, ap); va_end(ap);
}

// For the crash path: static buffer, no stack use to speak of.
static char d_crashBuf[900];
static void d_crashf(const char* fmt, ...) {
    va_list ap; va_start(ap, fmt); d_vwrite(d_crashBuf, sizeof d_crashBuf, fmt, ap); va_end(ap);
}

// ---------------------------------------------------------------- memory
struct DMem { unsigned totalMB, usedMB, freeMB, largestFreeKB, privateMB; };

static void d_memory(DMem& m) {
    MEMORYSTATUSEX s; s.dwLength = sizeof s; GlobalMemoryStatusEx(&s);
    m.totalMB = (unsigned)(s.ullTotalVirtual >> 20);
    m.freeMB = (unsigned)(s.ullAvailVirtual >> 20);
    m.usedMB = m.totalMB - m.freeMB;
    PROCESS_MEMORY_COUNTERS_EX p; p.cb = sizeof p; p.PrivateUsage = 0;
    K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&p, sizeof p);
    m.privateMB = (unsigned)(p.PrivateUsage >> 20);
    SIZE_T best = 0;
    MEMORY_BASIC_INFORMATION q;
    for (BYTE* a = (BYTE*)0x10000; VirtualQuery(a, &q, sizeof q);) {
        if (q.State == MEM_FREE && q.RegionSize > best) best = q.RegionSize;
        BYTE* next = (BYTE*)q.BaseAddress + q.RegionSize;
        if (next <= a) break;
        a = next;
    }
    m.largestFreeKB = (unsigned)(best >> 10);
}

// ---------------------------------------------------------------- modules (cached, so a crash never needs the loader lock)
struct DMod { BYTE* base; DWORD size; char name[64]; };
static DMod d_mods[320];
static volatile LONG d_modCount = 0;

static void d_scanModules() {
    static HMODULE h[320];
    DWORD need = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), h, sizeof h, &need)) return;
    DWORD n = need / sizeof(HMODULE); if (n > 320) n = 320;
    wchar_t win[MAX_PATH]; UINT winLen = GetWindowsDirectoryW(win, MAX_PATH);
    for (DWORD i = 0; i < n; i++) {
        bool known = false;
        for (LONG k = 0; k < d_modCount; k++) if (d_mods[k].base == (BYTE*)h[i]) { known = true; break; }
        if (known || d_modCount >= 320) continue;
        MODULEINFO mi; wchar_t path[MAX_PATH * 2];
        if (!K32GetModuleInformation(GetCurrentProcess(), h[i], &mi, sizeof mi)) continue;
        if (!GetModuleFileNameW(h[i], path, MAX_PATH * 2)) continue;
        path[MAX_PATH * 2 - 1] = 0;
        const wchar_t* leaf = wcsrchr(path, L'\\'); leaf = leaf ? leaf + 1 : path;
        DMod& m = d_mods[d_modCount];
        m.base = (BYTE*)mi.lpBaseOfDll; m.size = mi.SizeOfImage;
        if (!WideCharToMultiByte(CP_UTF8, 0, leaf, -1, m.name, sizeof m.name, nullptr, nullptr)) lstrcpyA(m.name, "(long name)");
        InterlockedIncrement(&d_modCount);
        if (!(winLen && _wcsnicmp(path, win, winLen) == 0)) logf("module (not part of Windows): %s", m.name);
    }
}

static const char* d_where(const void* address, DWORD& offset) {
    for (LONG k = 0; k < d_modCount; k++) {
        DWORD o = (DWORD)((BYTE*)address - d_mods[k].base);
        if ((BYTE*)address >= d_mods[k].base && o < d_mods[k].size) { offset = o; return d_mods[k].name; }
    }
    offset = (DWORD)address;
    return "(no module)";
}

// ---------------------------------------------------------------- off-screen images
typedef void* (__cdecl* RtCreateFn)(int w, int h);
static RtCreateFn o_rtCreate = nullptr;
static volatile LONG d_rtMade = 0, d_rtFailed = 0;
static int d_rtLastW = 0, d_rtLastH = 0;

static void* __cdecl hook_rtCreate(int w, int h) {
    void* caller = _ReturnAddress();
    d_rtLastW = w; d_rtLastH = h;
    void* r = o_rtCreate(w, h);
    if (r) InterlockedIncrement(&d_rtMade);
    else if (InterlockedIncrement(&d_rtFailed) <= 20) {
        DMem m; d_memory(m);
        DWORD off; const char* mod = d_where(caller, off);
        logf("IMAGE CREATION FAILED: %dx%d, requested by %s+0x%X, address space %u of %u MB used, largest free block %u KB",
             w, h, mod, off, m.usedMB, m.totalMB, m.largestFreeKB);
    }
    return r;
}

// ---------------------------------------------------------------- crash report
struct DFirst { DWORD code; void* address; };
static DFirst d_first[8];
static volatile LONG d_firstCount = 0;
static volatile LONG d_crashed = 0;
static LPTOP_LEVEL_EXCEPTION_FILTER d_prev = nullptr;
static DWORD d_startTick = 0;

// First-chance errors are only remembered here; many are harmless and handled by the program itself.
static LONG CALLBACK d_vectored(EXCEPTION_POINTERS* e) {
    DWORD c = e->ExceptionRecord->ExceptionCode;
    if ((c & 0xF0000000) == 0xC0000000) {
        LONG i = InterlockedIncrement(&d_firstCount) - 1;
        d_first[i & 7].code = c; d_first[i & 7].address = e->ExceptionRecord->ExceptionAddress;
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

static bool d_read(DWORD a, DWORD& v) {
    SIZE_T got = 0;
    return (a & 3) == 0 && ReadProcessMemory(GetCurrentProcess(), (void*)a, &v, 4, &got) && got == 4;
}

static LONG WINAPI d_unhandled(EXCEPTION_POINTERS* e) {
    if (InterlockedExchange(&d_crashed, 1) == 0) {
        static DMem m; static DWORD off; const char* mod;
        EXCEPTION_RECORD* r = e->ExceptionRecord; CONTEXT* c = e->ContextRecord;
        mod = d_where(r->ExceptionAddress, off);
        d_crashf("===== CRASH after %u s: code 0x%08X at %s+0x%X, thread %u", (GetTickCount() - d_startTick) / 1000, r->ExceptionCode, mod, off, GetCurrentThreadId());
        if (r->ExceptionCode == 0xC0000005 && r->NumberParameters >= 2)
            d_crashf("  tried to %s address 0x%08X", r->ExceptionInformation[0] == 0 ? "read" : r->ExceptionInformation[0] == 1 ? "write" : "execute", (DWORD)r->ExceptionInformation[1]);
        if (r->ExceptionCode == 0xE06D7363) d_crashf("  (C++ exception nobody handled, for example a failed memory request)");
        d_crashf("  eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X ebp=%08X esp=%08X", c->Eax, c->Ebx, c->Ecx, c->Edx, c->Esi, c->Edi, c->Ebp, c->Esp);
        d_memory(m);
        d_crashf("  address space %u of %u MB used, largest free block %u KB, private memory %u MB", m.usedMB, m.totalMB, m.largestFreeKB, m.privateMB);
        d_crashf("  off-screen images: %d made, %d failed, last request %dx%d", d_rtMade, d_rtFailed, d_rtLastW, d_rtLastH);
        static DWORD bp, next, ret; bp = c->Ebp;
        for (int i = 0; i < 24 && d_read(bp, next) && d_read(bp + 4, ret); i++) {
            mod = d_where((void*)ret, off); d_crashf("  frame %d: %s+0x%X", i, mod, off);
            if (next <= bp) break;
            bp = next;
        }
        // Raw scan as a second opinion: every stack value that points into a program file's range.
        static DWORD v; static int shown; shown = 0;
        for (DWORD a = c->Esp & ~3u, end = a + 0x2000; a < end && shown < 40 && d_read(a, v); a += 4) {
            mod = d_where((void*)v, off);
            if (_stricmp(mod, "Chrono Trigger.exe") == 0 || _stricmp(mod, "libcocos2d.dll") == 0 || _stricmp(mod, "version.dll") == 0) { d_crashf("  stack: %s+0x%X", mod, off); shown++; }
        }
        LONG n = d_firstCount, from = n > 8 ? n - 8 : 0;
        for (LONG i = from; i < n; i++) { mod = d_where(d_first[i & 7].address, off); d_crashf("  earlier error %d: 0x%08X at %s+0x%X", i + 1, d_first[i & 7].code, mod, off); }
        d_crashf("===== END OF CRASH REPORT");
    }
    LPTOP_LEVEL_EXCEPTION_FILTER p = d_prev;
    return p ? p(e) : EXCEPTION_CONTINUE_SEARCH;       // Windows and the game react exactly as they would without us
}

static void d_installFilter() {                        // the game's own runtime replaces the filter at startup, so re-check
    LPTOP_LEVEL_EXCEPTION_FILTER old = SetUnhandledExceptionFilter(d_unhandled);
    if (old != d_unhandled) d_prev = old;
}

// ---------------------------------------------------------------- graphics card, asked once on the game's drawing thread
static void d_logGraphics() {
    static bool done = false;
    if (done) return;
    done = true;
    typedef const unsigned char* (WINAPI* GetStringFn)(unsigned);
    HMODULE gl = GetModuleHandleA("opengl32.dll");
    GetStringFn f = gl ? (GetStringFn)GetProcAddress(gl, "glGetString") : nullptr;
    const unsigned char *v = f ? f(0x1F00) : nullptr, *r = f ? f(0x1F01) : nullptr, *g = f ? f(0x1F02) : nullptr;
    logf("graphics: %s | %s | %s", v ? (const char*)v : "?", r ? (const char*)r : "?", g ? (const char*)g : "?");
}

// ---------------------------------------------------------------- background watcher
static DWORD WINAPI d_watch(LPVOID) {
    DMem m; unsigned lastUsed = 0; int sinceLog = 0;
    for (int tick = 0;; tick++) {
        d_installFilter();
        d_scanModules();
        d_memory(m);
        unsigned diff = m.usedMB > lastUsed ? m.usedMB - lastUsed : lastUsed - m.usedMB;
        if (tick == 0 || diff >= 50 || sinceLog >= 60) {
            logf("memory: address space %u of %u MB used, largest free block %u KB, private %u MB, images %d made / %d failed",
                 m.usedMB, m.totalMB, m.largestFreeKB, m.privateMB, d_rtMade, d_rtFailed);
            lastUsed = m.usedMB; sinceLog = 0;
        }
        DWORD wait = tick < 10 ? 1000 : 5000;
        Sleep(wait); sinceLog += wait / 1000;
    }
}

static void d_start() {
    d_startTick = GetTickCount();
    typedef LONG(WINAPI* RtlGetVersionFn)(OSVERSIONINFOW*);
    OSVERSIONINFOW v = {}; v.dwOSVersionInfoSize = sizeof v;
    RtlGetVersionFn f = (RtlGetVersionFn)GetProcAddress(GetModuleHandleA("ntdll.dll"), "RtlGetVersion");
    if (f) f(&v);
    MEMORYSTATUSEX s; s.dwLength = sizeof s; GlobalMemoryStatusEx(&s);
    logf("########## game started, diagnostic build 1, Windows %u.%u.%u, RAM %u MB", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber, (unsigned)(s.ullTotalPhys >> 20));
    logf("memory limit for the game: %u MB (%s)", (unsigned)(s.ullTotalVirtual >> 20), s.ullTotalVirtual > 0x90000000ull ? "4 GB patch ACTIVE" : "4 GB patch NOT active");
    AddVectoredExceptionHandler(0, d_vectored);
    d_installFilter();
    HANDLE t = CreateThread(nullptr, 0, d_watch, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
}

static void d_stop() {
    if (!d_crashed) logf("game closed without a crash being reported after %u s, images %d made / %d failed", (GetTickCount() - d_startTick) / 1000, d_rtMade, d_rtFailed);
}
