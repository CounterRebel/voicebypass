#include "voicebypass.h"
#include <cstdarg>
#include <cstdio>
#include <share.h>
#include <intrin.h>
#include <MinHook.h>

static FILE* g_log = nullptr;
static CRITICAL_SECTION g_cs;
static wchar_t g_iniPath[MAX_PATH];
static bool g_lastGate = false;

void VbLog(const char* fmt, ...) {
    if (!g_log) return;
    EnterCriticalSection(&g_cs);
    va_list ap; va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
    LeaveCriticalSection(&g_cs);
}

void VbLoadSettings(void) {
    bool v = GetPrivateProfileIntW(L"VoiceBypass", L"bBypassVivox", 0, g_iniPath) != 0;
    if (v != g_lastGate) { g_lastGate = v; VB_LOG("[gate] bBypassVivox=%d", v ? 1 : 0); }
    g_bypassEnabled = v;
}

static void OpenLog(void) {
    wchar_t* docs = nullptr; size_t n = 0;
    _wdupenv_s(&docs, &n, L"USERPROFILE");
    if (!docs) return;
    wchar_t dir[MAX_PATH], p[MAX_PATH];
    swprintf_s(dir, L"%s\\Documents\\UnrealTournament\\Saved\\Logs", docs);
    CreateDirectoryW(dir, nullptr);
    swprintf_s(g_iniPath, L"%s\\Documents\\UnrealTournament\\Saved\\Config\\WindowsNoEditor\\VoiceBypass.ini", docs);
    swprintf_s(p, L"%s\\VoiceBypass.log", dir);
    g_log = _wfsopen(p, L"a", _SH_DENYNO);
    free(docs);
}

DWORD WINAPI PollThread(LPVOID) {
    InitializeCriticalSection(&g_cs);
    OpenLog();
    VB_LOG("[init] built %s %s", __DATE__, __TIME__);
    // UT4UU also installs MinHook detours during startup. Let it finish first;
    // racing both hook installers makes UT4UU miss IndexExpansionContent and
    // forces the game's slow full custom-content scan on every launch.
    for (int i = 0; i < 200; ++i) {
        if (GetModuleHandleW(L"UE4-UT4UU-Win64-Shipping.dll")) {
            Sleep(1000);
            break;
        }
        Sleep(50);
    }
    MH_Initialize();
    VbInstallMicOverlay();
    for (int i = 0; i < 2400; ++i) {
        HMODULE m = GetModuleHandleW(L"UE4-Vivox-Win64-Shipping.dll");
        if (m) { g_vivoxModule = m; g_vivoxBase = (uintptr_t)m; VbInstallHooks(); break; }
        Sleep(50);
    }
    while (true) { VbLoadSettings(); Sleep(1000); }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) { DisableThreadLibraryCalls(h); CreateThread(nullptr, 0, PollThread, nullptr, 0, nullptr); }
    return TRUE;
}
