#pragma once
#include <cstdint>
#include <windows.h>

void VbLog(const char* fmt, ...);
void VbLoadSettings(void);
void VbInstallHooks(void);
void VbInstallMicOverlay(void);
#define VB_LOG(fmt, ...) VbLog(fmt, ##__VA_ARGS__)

extern HMODULE   g_vivoxModule;
extern uintptr_t g_vivoxBase;
extern bool      g_bypassEnabled;

struct VbSlot { const char* name; uint32_t idx; void* detour; void** orig; };
