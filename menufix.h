// Fix for a bug in the game's menu input handler (Chrono Trigger, Steam build 11890051).
//
// About 60 windows (menus, shops, save screen, ...) use one class that turns button presses into
// actions. Its update function runs the window's action and afterwards writes to itself once more:
//     callback(...);  this->heldButtons &= pad->held();
// When the action closes the window, the handler has already been deleted at that point, so the
// write lands in freed memory and damages whatever is stored there next (heap corruption).
// The mouse/touch handler of the same class has the same flaw.
//
// Fix: both functions are called through a small wrapper that keeps the handler alive (retain)
// until the function has returned (release). Only two function pointers in the game's tables are
// changed, and only if this is exactly the game version the fix was made for.
#pragma once
#include <windows.h>
#include <string.h>

typedef void (__thiscall* MfRefFn)(void* self);
typedef void (__thiscall* MfUpdateFn)(void* self, float dt);
typedef void (__thiscall* MfTouchFn)(void* closure, void* arg);
static MfRefFn mf_retain = nullptr, mf_release = nullptr;
static MfUpdateFn mf_oUpdate = nullptr;
static MfTouchFn mf_oTouch = nullptr;

static bool mf_ready() {
    if (mf_retain && mf_release) return true;
    HMODULE coco = GetModuleHandleA("libcocos2d.dll"); if (!coco) return false;
    mf_release = (MfRefFn)GetProcAddress(coco, "?release@Ref@cocos2d@@QAEXXZ");
    mf_retain = (MfRefFn)GetProcAddress(coco, "?retain@Ref@cocos2d@@QAEXXZ");
    return mf_retain && mf_release;
}

static void __fastcall mf_update(void* self, void*, float dt) {
    if (!mf_ready()) { mf_oUpdate(self, dt); return; }
    mf_retain(self);
    mf_oUpdate(self, dt);
    mf_release(self);
}

struct MfClosure { void* table; void* handler; void* key; };      // the game's stored touch callback
static void __fastcall mf_touch(MfClosure* c, void*, void* arg) {
    if (!mf_ready()) { mf_oTouch(c, arg); return; }
    MfClosure copy = *c;                                           // the button that owns it may be deleted too
    mf_retain(copy.handler);
    mf_oTouch(&copy, arg);
    mf_release(copy.handler);
}

static bool mf_swap(void** slot, void* now) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    *slot = now;
    VirtualProtect(slot, sizeof(void*), old, &old);
    return true;
}

static bool mf_install(BYTE* base) {
    auto nt = (IMAGE_NT_HEADERS32*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != 0x64CC707F || nt->OptionalHeader.SizeOfImage < 0x3A6000) return false;
    static const BYTE start[] = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x14, 0x53, 0x8B, 0xD9 };
    static const BYTE lateWrite[] = { 0xFF, 0x50, 0x04, 0x21, 0x83, 0xD0, 0x02, 0x00, 0x00 };
    static const BYTE touch[] = { 0x83, 0xC1, 0x04, 0xE9 };
    if (memcmp(base + 0x1DCF10, start, sizeof start) || memcmp(base + 0x1DD083, lateWrite, sizeof lateWrite) ||
        memcmp(base + 0x1DD730, touch, sizeof touch)) return false;
    void** updateSlot = (void**)(base + 0x3A5EF4);                 // entry "update" of the handler class
    void** touchSlot = (void**)(base + 0x3A5CD4);                  // entry "call" of the touch callback
    if (*updateSlot != base + 0x1DCF10 || *touchSlot != base + 0x1DD730) return false;
    mf_oUpdate = (MfUpdateFn)*updateSlot;
    mf_oTouch = (MfTouchFn)*touchSlot;
    return mf_swap(updateSlot, (void*)mf_update) && mf_swap(touchSlot, (void*)mf_touch);
}
