// hooks.cpp - identification probe. No behaviour change.
#include "voicebypass.h"
#include <windows.h>
#include <intrin.h>
#include <array>
#include <cstdarg>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" {
#include <MinHook.h>
}

namespace {

using Fn1 = void* (*)(void*);
using Fn2 = void* (*)(void*, void*);
using Fn4 = void* (*)(void*, void*, void*, void*);

volatile LONG g_seq = 0;
HANDLE  g_hLog = INVALID_HANDLE_VALUE;
SRWLOCK g_lk = SRWLOCK_INIT;
const uint8_t* g_base = nullptr; size_t g_size = 0;
const uint8_t* g_tb = nullptr;   const uint8_t* g_te = nullptr;
std::vector<std::pair<const uint8_t*, const uint8_t*>> g_data;
void* g_ct[128] = {};
void* g_evT = nullptr;
void* g_liveObj = nullptr;
bool  g_liveDone = false;

void L(const char* fmt, ...) {
    char b[4096];
    int n = sprintf_s(b, "[%lu] ", GetTickCount());
    if (n < 0) n = 0;
    va_list ap; va_start(ap, fmt);
    int m = vsnprintf(b + n, sizeof(b) - (size_t)n - 2, fmt, ap);
    va_end(ap);
    if (m > 0) n += m;
    if (n > (int)sizeof(b) - 3) n = (int)sizeof(b) - 3;
    b[n++] = '\r'; b[n++] = '\n';
    AcquireSRWLockExclusive(&g_lk);
    if (g_hLog != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(g_hLog, b, (DWORD)n, &w, nullptr); }
    ReleaseSRWLockExclusive(&g_lk);
}

inline bool in(const void* p, const uint8_t* b, const uint8_t* e) {
    return (const uint8_t*)p >= b && (const uint8_t*)p < e;
}
inline bool inImg(const void* p) { return in(p, g_base, g_base + g_size); }
inline unsigned long long rv(const void* p) { return (unsigned long long)((const uint8_t*)p - g_base); }

void Hex(const char* tag, LONG s, const void* p, size_t n) {
    if (!p || IsBadReadPtr(p, n)) { L("seq=%ld %s <bad>", s, tag); return; }
    char b[3 * 200 + 1]; size_t o = 0; const uint8_t* q = (const uint8_t*)p;
    for (size_t i = 0; i < n && o + 4 < sizeof b; ++i) o += (size_t)sprintf_s(b + o, sizeof b - o, "%02x ", q[i]);
    L("seq=%ld %s %s", s, tag, b);
}
bool MapImage(HMODULE m) {
    auto* b = (const uint8_t*)m;
    auto* dos = (const IMAGE_DOS_HEADER*)b;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return false;
    auto* nt = (const IMAGE_NT_HEADERS64*)(b + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return false;
    if (nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return false;
    g_base = b; g_size = nt->OptionalHeader.SizeOfImage;
    auto* s = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s) {
        const uint8_t* sb = b + s->VirtualAddress;
        const uint8_t* se = sb + s->Misc.VirtualSize;
        if (s->Characteristics & IMAGE_SCN_MEM_EXECUTE) {
            if (!g_tb || sb < g_tb) g_tb = sb;
            if (se > g_te) g_te = se;
        } else if (s->Characteristics & IMAGE_SCN_MEM_READ) {
            g_data.emplace_back(sb, se);
        }
    }
    L("image %p size %llx text %llx-%llx data %zu", g_base,
      (unsigned long long)g_size, rv(g_tb), rv(g_te), g_data.size());
    return g_tb && g_te;
}

int ScoreVt(uint8_t** vt) {
    int sc = 0;
    for (int i = 0; i < 10; ++i) if (in(vt[i], g_tb, g_te)) ++sc;
    return sc;
}

void DumpQ(const char* tag, const uint8_t* p, int n) {
    for (int i = 0; i < n; ++i) {
        const uint8_t* q = p + i * 8;
        if (!inImg(q)) break;
        unsigned long long v = *(const unsigned long long*)q;
        const char* k = "none";
        if (in((const void*)v, g_tb, g_te)) k = "code";
        else if (inImg((const void*)v)) k = "data";
        L("%s +%d %llx = %llx %s", tag, i * 8, rv(q), v, k);
    }
}

uint8_t** FindVt(const char* want) {
    const size_t need = strlen(want) + 0x14;
    uint8_t** best = nullptr;
    int bestRun = -1;
    unsigned long long bestVt = 0, bestCol = 0;
    int hits = 0;
    for (auto& r : g_data) {
        for (const uint8_t* p = (const uint8_t*)(((uintptr_t)r.first + 7) & ~(uintptr_t)7);
             p + 16 <= r.second; p += 8) {
            if (!in(*(const uint8_t**)p, g_tb, g_te)) continue;
            if (p - 8 >= r.first && in(*(const uint8_t**)(p - 8), g_tb, g_te)) continue;
            int run = 0;
            while (run < 64) {
                const uint8_t* qa = p + run * 8;
                if (qa + 8 > r.second) break;
                if (!in(*(const uint8_t**)qa, g_tb, g_te)) break;
                ++run;
            }
            if (run < 5) continue;
            if (!inImg(p - 8)) continue;
            const uint8_t* colp = *(const uint8_t**)(p - 8);
            if (!inImg(colp)) continue;
            const uint32_t* col = (const uint32_t*)colp;
            if (col[0] != 1 || col[1] || col[2]) continue;
            if ((size_t)col[3] + need >= g_size) continue;
            if (strcmp((const char*)(g_base + col[3] + 0x10), want)) continue;
            ++hits;
            L("hit %d vt=%llx runlen=%d col=%llx", hits, rv(p), run, rv(colp));
            if (run > bestRun) { bestRun = run; best = (uint8_t**)p; bestVt = rv(p); bestCol = rv(colp); }
        }
    }
    L("hits=%d bestvt=%llx bestrun=%d bestcol=%llx", hits, bestVt, bestRun, bestCol);
    if (bestRun < 5) { L("reject %s", want); return nullptr; }
    DumpQ("  best", (const uint8_t*)best, 16);
    return best;
}
int Slots(uint8_t** vt) { int n = 0; while (n < 128 && in(vt[n], g_tb, g_te)) ++n; return n; }

bool Prefix(uint8_t** c, uint8_t** b, int n) {
    for (int i = 0; i < n; ++i) if (c[i] != b[i]) return false;
    return in(c[n], g_tb, g_te);
}

template<int N>
void* __fastcall probe(void* self, void* a1, void* a2, void* a3) {
    LONG s = InterlockedIncrement(&g_seq);
    if (!g_liveObj) {
        g_liveObj = self;
        if (!g_liveDone) { g_liveDone = true; L("seq=%ld LIVE vptr=%llx this=%p", s, rv(*(void**)self), self); }
    }
    L("seq=%ld CONN slot=%d ra=%llx this=%p a1=%p a2=%p a3=%p",
      s, N, rv(_ReturnAddress()), self, a1, a2, a3);
    Fn4 f = (Fn4)g_ct[N];
    return f ? f(self, a1, a2, a3) : nullptr;
}

void* __fastcall probeEv(void* self, void* a1, void* a2, void* a3) {
    LONG s = InterlockedIncrement(&g_seq);
    const uint8_t* ra = (const uint8_t*)_ReturnAddress();
    const uint8_t* fn = ra;
    for (int k = 0; k < 0x800; ++k) {
        const uint8_t* q = ra - k;
        if (q <= g_tb) { fn = q; break; }
        fn = q;
        if (*q == 0xCC && *(q - 1) == 0xCC) { fn = q + 1; break; }
    }
    L("seq=%ld EVT this=%p ra=%llx fn=%llx a1=%p a2=%p", s, self, rv(ra), rv(fn), a1, a2);
    Hex("EVTB1", s, a1, 48);
    if (a2 != a1) Hex("EVTB2", s, a2, 48);
    Fn4 f = (Fn4)g_evT;
    return f ? f(self, a1, a2, a3) : nullptr;
}

template<size_t... Is> auto Mk(std::index_sequence<Is...>) {
    return std::array<void*, sizeof...(Is)>{ (void*)&probe<(int)Is>... };
}
const auto kP = Mk(std::make_index_sequence<128>{});

int HookVt(uint8_t** vt, const char* lbl) {
    int n = Slots(vt);
    L("%s vt=%llx slots=%d", lbl, rv(vt), n);
    std::unordered_map<void*, int> seen;
    int h = 0;
    for (int i = 0; i < n; ++i) {
        void* a = vt[i];
        auto it = seen.find(a);
        if (it != seen.end()) { L("  slot %d rva %llx alias of %d", i, rv(a), it->second); continue; }
        seen.emplace(a, i);
        L("  slot %d rva %llx", i, rv(a));
        if (MH_CreateHook(a, kP[i], &g_ct[i]) != MH_OK) { L("  slot %d FAILED", i); continue; }
        MH_EnableHook(a); ++h;
    }
    return h;
}

void* g_tCfg = nullptr, *g_tInit = nullptr, *g_tIss3 = nullptr, *g_tIss1 = nullptr;
void* g_tSetCap = nullptr, *g_tVcd = nullptr, *g_tSetInt = nullptr, *g_tOop = nullptr;
struct Pending { char action[64]; char rid[32]; char* xml; void* req; bool used; };
Pending g_pend[16] = {};
volatile LONG g_pendN = 0;

void* g_pXml = nullptr, *g_pFree = nullptr;
void* g_pXmlToResp = nullptr, *g_pRespToXml = nullptr;
void* g_pGetRespFor = nullptr;
void* g_pMsgType = nullptr, *g_pRespTypeStr = nullptr;
void* g_tGetMsg = nullptr, *g_tDestroyMsg = nullptr;

bool Attr(const char* xml, const char* key, char* out, size_t cap) {
    const char* p = strstr(xml, key);
    if (!p) return false;
    p += strlen(key);
    if (*p != '"') return false;
    ++p;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < cap) out[i++] = *p++;
    out[i] = 0;
    return i > 0;
}

char* BuildResp(const char* action, const char* rid, const char* reqXml) {
    static char buf[4096];
    size_t o = 0;
    o += (size_t)sprintf_s(buf + o, sizeof buf - o,
        "<Response requestId=\"%s\" action=\"%s\" statusCode=\"0\" statusString=\"OK\">", rid, action);
    const char* p = reqXml;
    while (p && *p) {
        const char* h = strstr(p, "Handle>");
        if (!h) break;
        const char* open = h;
        while (open > reqXml && *open != '<') --open;
        const char* close = strchr(h, '<');
        if (!close) break;
        close = strchr(close, '>');
        if (!close) break;
        size_t n = (size_t)(close + 1 - open);
        if (o + n + 32 >= sizeof buf) break;
        memcpy(buf + o, open, n); o += n;
        p = close + 1;
    }
    o += (size_t)sprintf_s(buf + o, sizeof buf - o, "</Response>");
    char* out = (char*)malloc(o + 1);
    memcpy(out, buf, o + 1);
    return out;
}
void Chunks(const char* tag, LONG s, const char* x) {
    if (!x) return;
    size_t n = strlen(x), o = 0;
    while (o < n) { size_t k = n - o > 900 ? 900 : n - o; L("seq=%ld %s[%zu] %.*s", s, tag, o, (int)k, x + o); o += k; }
}
void DumpXml(const char* tag, LONG s, void* req) {
    if (!req || !g_pXml) return;
    char* x = nullptr;
    int rc = ((int(*)(void*, char**))g_pXml)(req, &x);
    L("seq=%ld %s rc=%d x=%p", s, tag, rc, x);
    if (x) { Chunks(tag, s, x); if (g_pFree) ((void(*)(void*))g_pFree)(x); }
}

void* __fastcall pGetMsg(void* out) {
    LONG s = InterlockedIncrement(&g_seq);
    Fn1 f = (Fn1)g_tGetMsg;
    void* r = f ? f(out) : nullptr;
    void* m = (out && inImg(*(void**)out)) ? *(void**)out : nullptr;
    if (m) { L("seq=%ld MSG real type=%d", s, *(int*)m); return r; }
    int idx = -1;
    for (int i = 0; i < 16; ++i) if (!g_pend[i].used && g_pend[i].action[0]) { idx = i; break; }
    if (idx < 0) return r;
    void* msg = nullptr;
    if (g_pGetRespFor) {
        __try { msg = ((void*(*)(void*))g_pGetRespFor)(g_pend[idx].req); }
        __except (EXCEPTION_EXECUTE_HANDLER) { L("seq=%ld getresp FAULT", s); }
    }
    L("seq=%ld getresp -> %p type=%d", s, msg, msg ? *(int*)msg : -1);
    if (msg) {
        int subtype = *(int*)((uint8_t*)msg + 0x18);
        if (g_pRespTypeStr) { const char* nm = nullptr; __try { nm = ((const char*(*)(int))g_pRespTypeStr)(subtype); } __except (EXCEPTION_EXECUTE_HANDLER) { nm = "FAULT"; } L("seq=%ld response subtype=%d name=%s", s, subtype, nm ? nm : "(null)"); }
        Hex("EMPTY", s, msg, 320);
        Hex("REQ", s, g_pend[idx].req, 200);
    }
    if (msg) {
        // +0x18 is the message subtype used for the type-name lookup, not a status code; leave it at 1.
        *(void**)((uint8_t*)msg + 0x20) = (void*)"OK";
        *(void**)((uint8_t*)msg + 0x28) = (void*)"OK";
        for (int q = 0x30; q <= 0x78; q += 8) *(void**)((uint8_t*)msg + q) = (void*)"OK";
        if (g_pRespTypeStr) {
            int subtype = *(int*)((uint8_t*)msg + 0x18);
            const char* nm2 = nullptr;
            __try { nm2 = ((const char*(*)(int))g_pRespTypeStr)(subtype); }
            __except (EXCEPTION_EXECUTE_HANDLER) { nm2 = "FAULT"; }
            L("seq=%ld postpatch response subtype=%d name=%s", s, subtype, nm2 ? nm2 : "(null)");
        }
        Hex("PATCHED", s, msg, 160);
        if (g_pRespToXml) {
            char* x3 = nullptr;
            int rc3 = -999;
            __try { rc3 = ((int(*)(void*, char**))g_pRespToXml)(msg, &x3); }
            __except (EXCEPTION_EXECUTE_HANDLER) { L("seq=%ld r2x FAULT", s); }
            L("seq=%ld r2x rc=%d", s, rc3);
            if (x3) { Chunks("RESPXML_OUT", s, x3); if (g_pFree) ((void(*)(void*))g_pFree)(x3); }
        }
    }
    g_pend[idx].used = true;    g_pend[idx].used = true;    if (msg) { if (out) { *(void**)out = msg; return (void*)0; } }
    return r;
}
void* __fastcall pDestroyMsg(void* m) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld DESTROY msg=%p type=%d", s, m, m ? *(int*)m : -1);
    Fn1 f = (Fn1)g_tDestroyMsg;
    return f ? f(m) : nullptr;
}
void* __fastcall pCfg(void* c, void* z) {
    LONG s = InterlockedIncrement(&g_seq);
    Fn2 f = (Fn2)g_tCfg; void* r = f ? f(c, z) : nullptr;
    L("seq=%ld SDK defaultcfg ret=%p size=%llu", s, r, (unsigned long long)z);
    Hex("CFG", s, r ? r : c, 320); return r;
}
void* __fastcall pInit(void* c, void* z) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK init3 cfg=%p size=%llu ra=%llx", s, c, (unsigned long long)z, rv(_ReturnAddress()));
    Hex("INITCFG", s, c, 320);
    Fn2 f = (Fn2)g_tInit; return f ? f(c, z) : nullptr;
}
void* __fastcall pIss3(void* req, void* h) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK issue3 req=%p type=%d ra=%llx", s, req, req ? *(int*)req : -1, rv(_ReturnAddress()));
    if (req) {
        L("seq=%ld REQ subtype=%d", s, *(int*)((uint8_t*)req + 0x18));
    }
    if (req && g_pMsgType) {
        int mt = -1;
        __try { mt = ((int(*)(void*))g_pMsgType)(req); } __except (EXCEPTION_EXECUTE_HANDLER) { mt = -2; }
        L("seq=%ld REQ msgtype=%d", s, mt);
    }
    if (req && g_pXml) {
        char* x = nullptr;
        ((int(*)(void*, char**))g_pXml)(req, &x);
        if (x) {
            int i = (int)(InterlockedIncrement(&g_pendN) % 16);
            g_pend[i].action[0] = 0; g_pend[i].rid[0] = 0; g_pend[i].req = req;
            Attr(x, "action=", g_pend[i].action, sizeof g_pend[i].action);
            Attr(x, "requestId=", g_pend[i].rid, sizeof g_pend[i].rid);
            if (g_pend[i].xml) free(g_pend[i].xml);
            g_pend[i].xml = _strdup(x);
            g_pend[i].used = false;
            L("seq=%ld PEND[%d] action=%s rid=%s", s, i, g_pend[i].action, g_pend[i].rid);
            if (g_pFree) ((void(*)(void*))g_pFree)(x);
        }
    }
    Fn2 f = (Fn2)g_tIss3;
    return f ? f(req, h) : nullptr;
}
void* __fastcall pIss1(void* req) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK issue1 req=%p type=%d", s, req, req ? *(int*)req : -1);
    Fn1 f = (Fn1)g_tIss1; return f ? f(req) : nullptr;
}
void* __fastcall pSetCap(void* req, void* a2, void* a3, void* a4) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK set_capture req=%p a2=%p a3=%p", s, req, a2, a3);
    Hex("SETCAP", s, req, 128); DumpXml("SETCAPXML", s, req);
    Fn4 f = (Fn4)g_tSetCap; return f ? f(req, a2, a3, a4) : nullptr;
}
void* __fastcall pVcd(void* a1, void* a2, void* a3, void* a4) {
    LONG s = InterlockedIncrement(&g_seq);
    Fn4 f = (Fn4)g_tVcd; void* r = f ? f(a1, a2, a3, a4) : nullptr;
    L("seq=%ld SDK virtual_capture ret=%p", s, r); Hex("VCD", s, r, 64); return r;
}
void* __fastcall pSetInt(void* n, void* v) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK set_int_var %s = %lld", s, (const char*)n, (long long)(intptr_t)v);
    Fn2 f = (Fn2)g_tSetInt; return f ? f(n, v) : nullptr;
}
void* __fastcall pOop(void* a) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld SDK oop_addr %s", s, (const char*)a);
    Fn1 f = (Fn1)g_tOop; return f ? f(a) : nullptr;
}

void Named(HMODULE m, const char* fn, void* det, void** t) {
    void* a = (void*)GetProcAddress(m, fn);
    if (!a) { L("SDK missing %s", fn); return; }
    if (MH_CreateHook(a, det, t) != MH_OK) { L("SDK hook fail %s", fn); return; }
    MH_EnableHook(a); L("SDK hooked %s @ %llx", fn, rv(a));
}

} // namespace

void* g_xT[4] = {};

template<int I>
void* __fastcall probeX(void* a1, void* a2, void* a3, void* a4) {
    LONG s = InterlockedIncrement(&g_seq);
    L("seq=%ld XF%d ra=%llx a1=%p a2=%p a3=%p", s, I, rv(_ReturnAddress()), a1, a2, a3);
    Fn4 f = (Fn4)g_xT[I];
    return f ? f(a1, a2, a3, a4) : nullptr;
}

const uint8_t* FindBytes(const char* s) {
    size_t n = strlen(s);
    for (auto& r : g_data) {
        if ((size_t)(r.second - r.first) < n) continue;
        for (const uint8_t* p = r.first; p + n <= r.second; ++p)
            if (memcmp(p, s, n) == 0) return p;
    }
    return nullptr;
}

int HookStr(const char* needle, int idx) {
    const uint8_t* t = FindBytes(needle);
    if (!t) { L("str missing: %s", needle); return 0; }
    L("str '%s' at %llx", needle, rv(t));
    const uint8_t* fn = nullptr;
    for (const uint8_t* p = g_tb; p + 7 < g_te; ++p) {
        if (!((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x8D)) continue;
        if ((p[2] & 0xC7) != 0x05) continue;
        int32_t d = *(const int32_t*)(p + 3);
        if (p + 7 + (ptrdiff_t)d != t) continue;
        fn = p;
        for (int k = 0; k < 0x800; ++k) {
            const uint8_t* q = p - k;
            if (q <= g_tb) { fn = q; break; }
            fn = q;
            if (*q == 0xCC && *(q - 1) == 0xCC) { fn = q + 1; break; }
        }
        break;
    }
    if (!fn) { L("no xref: %s", needle); return 0; }
    L("xf '%s' -> fn %llx", needle, rv(fn));
    void* det = (void*)&probeX<0>;
    if (idx == 1) det = (void*)&probeX<1>;
    else if (idx == 2) det = (void*)&probeX<2>;
    else if (idx == 3) det = (void*)&probeX<3>;
    if (MH_CreateHook((void*)fn, det, &g_xT[idx]) != MH_OK) { L("xf hook FAILED %s", needle); return 0; }
    MH_EnableHook((void*)fn);
    return 1;
}

void VbInstallHooks(void) {
    char p[MAX_PATH] = {};
    GetEnvironmentVariableA("USERPROFILE", p, MAX_PATH);
    strcat_s(p, "\\Documents\\UnrealTournament\\Saved\\Logs\\VoiceBypass.probe.log");
    g_hLog = CreateFileA(p, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

    L("=== probe %s %s ===", __DATE__, __TIME__);

    MH_STATUS st = MH_Initialize();
    if (st != MH_OK && st != MH_ERROR_ALREADY_INITIALIZED) L("MH_Initialize %d", st);

    HMODULE vx = GetModuleHandleW(L"UE4-Vivox-Win64-Shipping.dll");
    if (!vx) { L("FAIL vivox module"); return; }
    if (!MapImage(vx)) { L("FAIL MapImage"); return; }

    int tot = 0;

    uint8_t** ev = FindVt(".?AVDebugClientApiEventHandler@VivoxClientApi@@");
    if (ev && in(ev[0], g_tb, g_te)) {
        L("HANDLER vt=%llx slot0=%llx", rv(ev), rv(ev[0]));
        if (MH_CreateHook(ev[0], (void*)&probeEv, &g_evT) == MH_OK) { MH_EnableHook(ev[0]); ++tot; }
        else L("HANDLER hook FAILED");
    } else L("FAIL handler TD");

    tot += HookStr("delaying login until logout is complete", 0);
    tot += HookStr("outstandingRequestCount", 1);
    tot += HookStr("onConnectFailed", 2);
    tot += HookStr("onChannelJoined", 3);

    const uint8_t* want0 = g_base + 0x148A0;
    for (auto& r : g_data) {
        for (const uint8_t* q = (const uint8_t*)(((uintptr_t)r.first + 7) & ~(uintptr_t)7);
             q + 8 <= r.second; q += 8) {
            if (*(const uint8_t**)q != want0) continue;
            L("connvt candidate %llx", rv(q));
            DumpQ("  vt", q, 40);
            tot += HookVt((uint8_t**)q, "CONN");
            break;
        }
    }

    HMODULE sdk = GetModuleHandleW(L"vivoxsdk_x64.dll");
    if (sdk) {
        g_pXml = (void*)GetProcAddress(sdk, "vx_request_to_xml");
        g_pFree = (void*)GetProcAddress(sdk, "vx_free");
        g_pXmlToResp = (void*)GetProcAddress(sdk, "vx_xml_to_response");
        g_pGetRespFor = (void*)GetProcAddress(sdk, "vx_get_response_for");
        g_pMsgType = (void*)GetProcAddress(sdk, "vx_get_message_type");
        g_pRespTypeStr = (void*)GetProcAddress(sdk, "vx_get_response_type_string");
        g_pRespToXml = (void*)GetProcAddress(sdk, "vx_response_to_xml");
        L("helpers req=%p x2r=%p grf=%p mt=%p rts=%p r2x=%p", g_pXml, g_pXmlToResp, g_pGetRespFor, g_pMsgType, g_pRespTypeStr, g_pRespToXml);
        Named(sdk, "vx_get_message", (void*)&pGetMsg, &g_tGetMsg);
        Named(sdk, "vx_destroy_message", (void*)&pDestroyMsg, &g_tDestroyMsg);
        Named(sdk, "vx_issue_request3", (void*)&pIss3, &g_tIss3);
        Named(sdk, "vx_issue_request", (void*)&pIss1, &g_tIss1);
        Named(sdk, "vx_req_aux_set_capture_device_create", (void*)&pSetCap, &g_tSetCap);
        Named(sdk, "vx_virtual_capture_device_create", (void*)&pVcd, &g_tVcd);
        Named(sdk, "vx_set_int_var", (void*)&pSetInt, &g_tSetInt);
        Named(sdk, "vx_set_out_of_process_server_address", (void*)&pOop, &g_tOop);
    } else L("SDK not loaded");
    L("installed %d hooks", tot);
}
HMODULE g_vivoxModule = nullptr;
unsigned long long g_vivoxBase = 0;
bool g_bypassEnabled = true;



































