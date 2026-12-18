// Wheel rates test: maps the real SR_GameServer.exe at 0x480000 (like sighttest), replaces the server's own roll
// functions 0x5ECCF0 / 0x5ECDB0 with fakes (jmp), loads wheeltest\dbghelp.dll with [wheel] rates, then calls the
// hooked call sites' new targets many times and checks the rates.
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

static BYTE g_image[0xE00000];

static int g_fakeCount = 0, g_fakePicks = 0;
static BYTE __fastcall FakeCount(void*, void*, int, int) { g_fakeCount++; return 5; }
static const char* kNames[5] = { "MATTR_STR", "MATTR_INT", "MATTR_DUR", "MATTR_HR", "MATTR_EVADE_BLOCK" };
static char g_long[64];
static DWORD g_seed = 12345;
static DWORD Rnd() { g_seed = g_seed * 1103515245 + 12345; return (g_seed >> 8); }
static void __fastcall FakePick(void*, void*, DWORD, void* s)
{
    g_fakePicks++;
    const char* n = kNames[Rnd() % 5];
    BYTE* b = (BYTE*)s; size_t len = strlen(n);
    if (len < 16) { memcpy(b + 4, n, len + 1); *(DWORD*)(b + 0x18) = 15; }
    else { strcpy_s(g_long, n); *(char**)(b + 4) = g_long; *(DWORD*)(b + 0x18) = 31; }
    *(DWORD*)(b + 0x14) = (DWORD)len;
}
static DWORD __fastcall FakeValue(void*, void*) { return 42; }

static void Jmp(DWORD at, void* to) { BYTE* p = (BYTE*)at; p[0] = 0xE9; *(LONG*)(p + 1) = (LONG)((DWORD)to - (at + 5)); }
static DWORD CallTarget(DWORD at) { return at + 5 + *(LONG*)(at + 1); }

typedef BYTE  (__fastcall* CountFn)(void*, void*, int, int);
typedef void  (__fastcall* PickFn)(void*, void*, DWORD, void*);
typedef DWORD (__fastcall* ValueFn)(void*, void*);

static int fails = 0;
static void Check(bool ok, const char* what) { printf("%s  %s\n", ok ? "OK  " : "FAIL", what); if (!ok) fails++; }
static bool Near(double got, double want, double tol) { return fabs(got - want) <= tol; }

int main()
{
    DWORD lo = (DWORD)g_image, hi = lo + sizeof(g_image);
    FILE* f = nullptr; fopen_s(&f, "C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS1\\SR_GameServer.exe", "rb");
    if (!f) { printf("cannot open SR_GameServer.exe\n"); return 1; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    BYTE* file = (BYTE*)malloc(n); fread(file, 1, n, f); fclose(f);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(file + ((IMAGE_DOS_HEADER*)file)->e_lfanew);
    DWORD base = nt->OptionalHeader.ImageBase;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD va = base + s[i].VirtualAddress, len = min(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        if (va < lo || va + max(s[i].Misc.VirtualSize, len) > hi) { printf("section outside the array\n"); return 1; }
        memcpy((void*)va, file + s[i].PointerToRawData, len);
    }
    DWORD old; VirtualProtect(g_image, sizeof(g_image), PAGE_EXECUTE_READWRITE, &old);
    Jmp(0x5ECCF0, (void*)&FakeCount);
    Jmp(0x5ECDB0, (void*)&FakePick);

    CreateDirectoryA("wheeltest", nullptr);
    CopyFileA("..\\bin\\dbghelp.dll", "wheeltest\\dbghelp.dll", FALSE);
    DeleteFileA("wheeltest\\GS_silk.log");
    FILE* ini = nullptr; fopen_s(&ini, "wheeltest\\dbghelp.ini", "w");
    fprintf(ini, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n"
                 "[unique]\nhide_notice=0\n"
                 "[wheel]\nlines_legend=0,0,0,0,0,0,0,0,0,10000\nlines_rare=5000,5000\n"
                 "options=MATTR_STR:300, MATTR_DUR:0, MATTR_EVADE_BLOCK:200, bad\n"
                 "values_str=1,1,1,1,1,5\nlog=0\n"
                 "options_weapon=MATTR_STR:0\nmax_same=1\nkeep_lines=2\ngrade_star=legend\n");
    fclose(ini);
    if (!LoadLibraryA("wheeltest\\dbghelp.dll")) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }

    const BYTE* v2 = (const BYTE*)0x5EDB45;
    Check(*(BYTE*)0x5ED914 == 0xE8 && CallTarget(0x5ED914) != 0x5ECCF0, "line count call redirected");
    Check(*(BYTE*)0x5ED9D2 == 0xE8 && CallTarget(0x5ED9D2) != 0x5ECDB0, "option call redirected");
    Check(*(BYTE*)0x5EDA2A == 0xE8, "value call 1 redirected");
    Check(v2[0] == 0x8B && v2[1] == 0xCE && v2[2] == 0xE8 && CallTarget(0x5EDB47) == CallTarget(0x5EDA2A), "value call 2 = mov ecx,esi / call same hook");
    Check(*(BYTE*)0x5ED810 == 0xE9 && *(BYTE*)0x5ED815 == 0x90 && *(BYTE*)0x5ED816 == 0x90, "wheel entry hooked (jmp + 2 nop)");
    BYTE* stub = (BYTE*)CallTarget(0x5ED810);
    Check(stub[0] == 0x51 && stub[1] == 0xE8 && stub[6] == 0x59 && stub[7] == 0x6A && stub[14] == 0xE9 && CallTarget((DWORD)stub + 14) == 0x5ED817,
          "entry stub: push ecx / call WheelBegin / pop ecx / push -1 / push / jmp 0x5ED817");
    typedef void (__cdecl* BeginFn)();
    BeginFn begin = (BeginFn)CallTarget((DWORD)stub + 1);
    Check(*(WORD*)0x5ED926 == 0x9090, "keep_lines=2 -> jnz at 0x5ED926 is 90 90");
    CountFn count = (CountFn)CallTarget(0x5ED914);
    PickFn  pick  = (PickFn)CallTarget(0x5ED9D2);
    ValueFn value = (ValueFn)CallTarget(0x5EDA2A);

    int c11 = 0; for (int i = 0; i < 2000; i++) c11 += count(nullptr, nullptr, 2, 1) == 11;
    Check(c11 == 2000, "Seal of Sun (legend) with lines_legend=...,10000 -> always 11 lines");
    int c2 = 0, c3 = 0, other = 0; for (int i = 0; i < 20000; i++) { BYTE r = count(nullptr, nullptr, 1, 1); if (r == 2) c2++; else if (r == 3) c3++; else other++; }
    printf("      Moon (rare) 5000/5000: 2 lines %.1f%%, 3 lines %.1f%%, other %d\n", c2 / 200.0, c3 / 200.0, other);
    Check(!other && Near(c2 / 200.0, 50, 2), "Moon (rare) lines_rare=5000,5000 -> 2 or 3 lines, ~50/50");
    int before = g_fakeCount; BYTE rn = count(nullptr, nullptr, 0, 0); BYTE rm = count(nullptr, nullptr, 0, 2);
    Check(rn == 5 && g_fakeCount == before + 1, "normal without lines_ -> server's own roll");
    Check(rm == 11, "grade_star=legend -> Seal of Star uses lines_legend (11)");

    BYTE str[0x1C]; int hits[5] = {}; const int N = 50000;
    for (int i = 0; i < N; i++) {
        begin(); memset(str, 0, sizeof(str)); pick(nullptr, nullptr, 0x01010000, str);   // armor (general options=)
        const char* nm = *(DWORD*)(str + 0x18) >= 16 ? *(const char**)(str + 4) : (const char*)(str + 4);
        for (int k = 0; k < 5; k++) if (!strcmp(nm, kNames[k])) hits[k]++;
    }
    // DB weights here all equal (fake), rates 300/100/0/100/200 -> 300/700, 100/700, 0, 100/700, 200/700
    double want[5] = { 300 / 7.0, 100 / 7.0, 0, 100 / 7.0, 200 / 7.0 };
    for (int k = 0; k < 5; k++) printf("      %-18s %5.1f%% (want %5.1f%%)\n", kNames[k], hits[k] * 100.0 / N, want[k]);
    bool okp = hits[2] == 0; for (int k = 0; k < 5; k++) okp = okp && Near(hits[k] * 100.0 / N, want[k], 1.0);
    Check(okp, "options= rates (STR x3, DUR never, long name EVADE_BLOCK x2)");
    int wstr = 0; for (int i = 0; i < 20000; i++) { begin(); memset(str, 0, sizeof(str)); pick(nullptr, nullptr, 0x06010000, str);
        const char* nm = *(DWORD*)(str + 0x18) >= 16 ? *(const char**)(str + 4) : (const char*)(str + 4); wstr += !strcmp(nm, "MATTR_STR"); }
    Check(wstr == 0, "options_weapon=MATTR_STR:0 -> weapons never get STR (wins over options=)");
    bool distinct = true;
    for (int r = 0; r < 2000 && distinct; r++) {
        begin(); char seen[4][24] = {};
        for (int k = 0; k < 4; k++) {
            memset(str, 0, sizeof(str)); pick(nullptr, nullptr, 0x01010000, str);
            const char* nm = *(DWORD*)(str + 0x18) >= 16 ? *(const char**)(str + 4) : (const char*)(str + 4);
            for (int j = 0; j < k; j++) if (!strcmp(seen[j], nm)) distinct = false;
            strcpy_s(seen[k], nm);
        }
    }
    Check(distinct, "max_same=1 -> 4 lines on one item are 4 different options (2000 items)");

    static DWORD list[6] = { 1, 2, 3, 4, 6, 7 };
    DWORD obj[8] = { 0x00E02E54, 0x00737472, 0, 0, 0, (DWORD)list, (DWORD)(list + 6), 0 };
    int vh[8] = {}; for (int i = 0; i < 60000; i++) { DWORD v = value(obj, nullptr); if (v < 8) vh[v]++; }
    printf("      STR values: 1:%.1f 2:%.1f 3:%.1f 4:%.1f 6:%.1f 7:%.1f %%\n", vh[1] / 600.0, vh[2] / 600.0, vh[3] / 600.0, vh[4] / 600.0, vh[6] / 600.0, vh[7] / 600.0);
    Check(Near(vh[7] / 600.0, 50, 1.5) && Near(vh[1] / 600.0, 10, 1) && !vh[5] && !vh[0], "values_str=1,1,1,1,1,5 -> +7 ~50%, others ~10%");
    static void* fakeVt[4] = { nullptr, nullptr, (void*)&FakeValue, nullptr };
    DWORD obj2[8] = { (DWORD)fakeVt, 0x00696E74, 0, 0, 0, 0, 0, 0 };
    Check(value(obj2, nullptr) == 42, "other value object -> its own function (server)");

    Sleep(1500);
    printf(fails ? "\nFAILED (%d)\n" : "\nALL OK\n", fails);
    return fails;
}
