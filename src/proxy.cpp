#include <windows.h>

static HMODULE Real(void) {
    static HMODULE m = nullptr;
    if (!m) {
        wchar_t p[MAX_PATH];
        if (GetSystemDirectoryW(p, MAX_PATH)) { lstrcatW(p, L"\\version.dll"); m = LoadLibraryW(p); }
    }
    return m;
}

extern "C" {

BOOL WINAPI vb_GetFileVersionInfoA(LPCSTR a, DWORD b, DWORD c, LPVOID d)
{ typedef BOOL (WINAPI* F)(LPCSTR,DWORD,DWORD,LPVOID); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoA"); return f?f(a,b,c,d):FALSE; }

BOOL WINAPI vb_GetFileVersionInfoW(LPCWSTR a, DWORD b, DWORD c, LPVOID d)
{ typedef BOOL (WINAPI* F)(LPCWSTR,DWORD,DWORD,LPVOID); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoW"); return f?f(a,b,c,d):FALSE; }

BOOL WINAPI vb_GetFileVersionInfoExW(DWORD a, LPCWSTR b, DWORD c, DWORD d, LPVOID e)
{ typedef BOOL (WINAPI* F)(DWORD,LPCWSTR,DWORD,DWORD,LPVOID); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoExW"); return f?f(a,b,c,d,e):FALSE; }

DWORD WINAPI vb_GetFileVersionInfoSizeA(LPCSTR a, LPDWORD b)
{ typedef DWORD (WINAPI* F)(LPCSTR,LPDWORD); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoSizeA"); return f?f(a,b):0; }

DWORD WINAPI vb_GetFileVersionInfoSizeW(LPCWSTR a, LPDWORD b)
{ typedef DWORD (WINAPI* F)(LPCWSTR,LPDWORD); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoSizeW"); return f?f(a,b):0; }

DWORD WINAPI vb_GetFileVersionInfoSizeExW(DWORD a, LPCWSTR b, LPDWORD c)
{ typedef DWORD (WINAPI* F)(DWORD,LPCWSTR,LPDWORD); static F f; if (!f) f=(F)GetProcAddress(Real(),"GetFileVersionInfoSizeExW"); return f?f(a,b,c):0; }

DWORD WINAPI vb_VerFindFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPSTR e, PUINT f1, LPSTR g, PUINT h)
{ typedef DWORD (WINAPI* F)(DWORD,LPCSTR,LPCSTR,LPCSTR,LPSTR,PUINT,LPSTR,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerFindFileA"); return f?f(a,b,c,d,e,f1,g,h):0; }

DWORD WINAPI vb_VerFindFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPWSTR e, PUINT f1, LPWSTR g, PUINT h)
{ typedef DWORD (WINAPI* F)(DWORD,LPCWSTR,LPCWSTR,LPCWSTR,LPWSTR,PUINT,LPWSTR,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerFindFileW"); return f?f(a,b,c,d,e,f1,g,h):0; }

DWORD WINAPI vb_VerInstallFileA(DWORD a, LPCSTR b, LPCSTR c, LPCSTR d, LPCSTR e, LPSTR f1, PUINT g)
{ typedef DWORD (WINAPI* F)(DWORD,LPCSTR,LPCSTR,LPCSTR,LPCSTR,LPSTR,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerInstallFileA"); return f?f(a,b,c,d,e,f1,g):0; }

DWORD WINAPI vb_VerInstallFileW(DWORD a, LPCWSTR b, LPCWSTR c, LPCWSTR d, LPCWSTR e, LPWSTR f1, PUINT g)
{ typedef DWORD (WINAPI* F)(DWORD,LPCWSTR,LPCWSTR,LPCWSTR,LPCWSTR,LPWSTR,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerInstallFileW"); return f?f(a,b,c,d,e,f1,g):0; }

DWORD WINAPI vb_VerLanguageNameA(DWORD a, LPSTR b, DWORD c)
{ typedef DWORD (WINAPI* F)(DWORD,LPSTR,DWORD); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerLanguageNameA"); return f?f(a,b,c):0; }

DWORD WINAPI vb_VerLanguageNameW(DWORD a, LPWSTR b, DWORD c)
{ typedef DWORD (WINAPI* F)(DWORD,LPWSTR,DWORD); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerLanguageNameW"); return f?f(a,b,c):0; }

BOOL WINAPI vb_VerQueryValueA(LPCVOID a, LPCSTR b, LPVOID* c, PUINT d)
{ typedef BOOL (WINAPI* F)(LPCVOID,LPCSTR,LPVOID*,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerQueryValueA"); return f?f(a,b,c,d):FALSE; }

BOOL WINAPI vb_VerQueryValueW(LPCVOID a, LPCWSTR b, LPVOID* c, PUINT d)
{ typedef BOOL (WINAPI* F)(LPCVOID,LPCWSTR,LPVOID*,PUINT); static F f; if (!f) f=(F)GetProcAddress(Real(),"VerQueryValueW"); return f?f(a,b,c,d):FALSE; }

}
