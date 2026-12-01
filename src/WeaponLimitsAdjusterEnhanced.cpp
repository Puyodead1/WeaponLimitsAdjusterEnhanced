// WeaponLimitsAdjusterEnhanced - GTA V Enhanced 1.0.1158.x
//
// Lifts the hard cap on weapon components (CWeaponComponentInfo).  The game keeps the component infos in a
// static array of 470 pointers at exe+0x47CC538 whose element count sits right behind it at exe+0x47CD3E8;
// the pool that owns the objects is created with a built-in size of 470 (config key "cweaponcomponentinfo").
// Total components in Enhanced's own packs = 465, so RDE's 6 laser components overflow the array by one entry
// and corrupt memory (later crash while loading DLC content).
//
// This plugin allocates a bigger array + count near the exe, copies whatever the game already stored, and
// rewrites the RIP-relative displacement of all 11 array references and 17 count references (table in
// sites.inc, generated from the 1.0.1158.16 image).  Every site is verified before anything is written; if a
// single one does not resolve to the expected target, nothing is patched.  It also raises the pool's built-in
// default so the pool is big enough when gameconfig.xml has no entry.
//
// WeaponLimitsAdjusterEnhanced.ini:   [WeaponLimitsAdjusterEnhanced]  CWeaponComponentInfo = 1024

#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>

struct SiteRef { uint32_t rva; uint32_t extra; };
#include "sites.inc"

static char g_dir[MAX_PATH];

static void Log(const char* fmt, ...)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%sWeaponLimitsAdjusterEnhanced.log", g_dir);
    FILE* f = fopen(path, "a");
    if (!f) return;
    va_list ap; va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
    fputc('\n', f); fclose(f);
}

static uint8_t* AllocNear(uint8_t* target, size_t size)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    const uintptr_t gran = si.dwAllocationGranularity;
    const uintptr_t t = (uintptr_t)target;
    // all sites live in the exe image, so stay well inside +-2 GB of the image base
    for (uintptr_t off = 0x7000000; off < 0x60000000; off += 0x100000)
        for (int dir = 0; dir < 2; ++dir)
        {
            uintptr_t a = (dir ? t - off : t + off) & ~(gran - 1);
            void* p = VirtualAlloc((void*)a, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
            if (p) return (uint8_t*)p;
        }
    return nullptr;
}

static bool SiteOk(uint8_t* base, const SiteRef& s, uint32_t targetRva)
{
    int32_t disp = *(int32_t*)(base + s.rva);
    int64_t tgt = (int64_t)(base + s.rva + 4 + s.extra) + disp;
    return tgt == (int64_t)(base + targetRva);
}

static void PatchSite(uint8_t* base, const SiteRef& s, uint8_t* newTarget)
{
    uint8_t* p = base + s.rva;
    int64_t d = (int64_t)(newTarget - (p + 4 + s.extra));
    DWORD old;
    VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old);
    *(int32_t*)p = (int32_t)d;
    VirtualProtect(p, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 4);
}

static bool Apply()
{
    uint8_t* base = (uint8_t*)GetModuleHandleA(nullptr);

    // 1) verify every site
    int bad = 0;
    for (const SiteRef& s : kArrSites) if (!SiteOk(base, s, kArrRva)) ++bad;
    for (const SiteRef& s : kCntSites) if (!SiteOk(base, s, kCntRva)) ++bad;
    if (bad)
    {
        Log("%d of %d sites did not resolve to the expected array/count - wrong game build? nothing patched",
            bad, (int)(sizeof(kArrSites) / sizeof(kArrSites[0]) + sizeof(kCntSites) / sizeof(kCntSites[0])));
        return false;
    }

    char ini[MAX_PATH];
    snprintf(ini, sizeof(ini), "%sWeaponLimitsAdjusterEnhanced.ini", g_dir);
    UINT cap = GetPrivateProfileIntA("WeaponLimitsAdjusterEnhanced", "CWeaponComponentInfo", 1024, ini);
    if (cap < 470) cap = 470;
    if (cap > 8192) cap = 8192;

    // 2) new storage: [cap pointers][16 bytes pad][count + 8 bytes (some sites clear the count with a qword store)]
    size_t bytes = (size_t)cap * 8 + 16 + 16 + 64;
    uint8_t* mem = AllocNear(base, bytes);
    if (!mem) { Log("could not allocate %zu bytes near the image", bytes); return false; }
    uint8_t* newArr = mem;
    uint8_t* newCnt = mem + (size_t)cap * 8 + 16;
    // keep whatever the game already stored (patch may run after some init)
    memcpy(newArr, base + kArrRva, 470 * 8);
    memcpy(newCnt, base + kCntRva, 8);

    // 3) re-point
    for (const SiteRef& s : kArrSites) PatchSite(base, s, newArr);
    for (const SiteRef& s : kCntSites) PatchSite(base, s, newCnt);
    Log("component array moved: capacity %u (was 470), array %p, count %p", cap, newArr, newCnt);

    // 4) pool default:  BA CF 3C E3 BA | 41 B8 imm32 | E8   (config lookup for hash of "cweaponcomponentinfo")
    static const uint8_t sig[] = { 0xBA, 0xCF, 0x3C, 0xE3, 0xBA, 0x41, 0xB8, 0xD6, 0x01, 0x00, 0x00, 0xE8 };
    auto dos = (const IMAGE_DOS_HEADER*)base;
    auto nt = (const IMAGE_NT_HEADERS64*)(base + dos->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    uint8_t* hit = nullptr; int hits = 0;
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i)
    {
        if (!(sec[i].Characteristics & IMAGE_SCN_MEM_EXECUTE)) continue;
        uint8_t* s = base + sec[i].VirtualAddress;
        size_t n = sec[i].Misc.VirtualSize;
        for (size_t o = 0; o + sizeof(sig) <= n; ++o)
            if (s[o] == sig[0] && memcmp(s + o, sig, sizeof(sig)) == 0) { hit = s + o; ++hits; }
    }
    if (hits == 1)
    {
        DWORD old;
        VirtualProtect(hit + 7, 4, PAGE_EXECUTE_READWRITE, &old);
        *(uint32_t*)(hit + 7) = cap;
        VirtualProtect(hit + 7, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), hit + 7, 4);
        Log("pool default 470 -> %u (exe+0x%llX)", cap, (unsigned long long)(hit - base));
    }
    else
        Log("pool default signature matches: %d (need exactly 1); gameconfig entry must raise the pool", hits);
    return true;
}

static DWORD WINAPI Retry(LPVOID)
{
    for (int i = 0; i < 100; ++i) { Sleep(50); if (Apply()) return 0; }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID)
{
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    DisableThreadLibraryCalls(mod);
    GetModuleFileNameA(mod, g_dir, MAX_PATH);
    char* s = strrchr(g_dir, '\\'); if (s) s[1] = 0;
    Log("WeaponLimitsAdjusterEnhanced loaded");
    // NOTE: a failed verification is permanent (wrong build), so only retry if the module is not ready
    Apply();
    return TRUE;
}
