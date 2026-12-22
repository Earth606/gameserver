// v7.2 test: job suit stone value (FdValueHook at 0x5EF9DE with the item in esi) + job_tiers parsing.
#define _CRT_RAND_S
#include <stdlib.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
static void Log(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
#include "../src/FlagDevilBlues.cpp"

static BYTE g_big[0x800000];
static DWORD g_esp, g_stubEsp, g_res, g_ret, g_jump, g_retEax, g_stack14;
static DWORD g_in_fn, g_in_ebx, g_in_esi;

__declspec(naked) static void Back()
{
    __asm {
        mov g_res, ebx
        mov g_retEax, eax
        mov ecx, [esp + 0x14]
        mov g_stack14, ecx
        mov g_stubEsp, esp
        mov esp, g_esp
        popad
        ret
    }
}

static int __stdcall Value10() { return 10; }

__declspec(naked) static void RunVal()
{
    __asm {
        pushad
        mov g_esp, esp
        sub esp, 0x40
        mov eax, g_in_fn
        mov ebx, g_in_ebx
        mov esi, g_in_esi
        jmp dword ptr [g_jump]
    }
}

struct Ref { BYTE pad[0x80]; DWORD type; BYTE pad2[0xB4 - 0x84]; struct { LONG t; BYTE lv; BYTE x[3]; } req[4]; };
struct Data { BYTE pad[0x18]; Ref* ref; };
struct ItemX { BYTE pad[0x34]; Data* d; };

static DWORD Pack(int t1, int t2, int t3, int t4) { return (t1 << 4) | (t2 << 10) | (t3 << 16) | (t4 << 24); }

int main()
{
    BYTE* r = (BYTE*)0x5E0000;
    DWORD oldp;
    if ((BYTE*)g_big > r || (BYTE*)g_big + sizeof(g_big) < r + 0x20000 || !VirtualProtect(r, 0x20000, PAGE_EXECUTE_READWRITE, &oldp)) {
        printf("0x5E0000 not inside the test image\n"); return 2; }
    memset(r, 0xCC, 0x20000);
    memcpy((void*)0x5EF9DE, "\xFF\xD0\x89\x44\x24\x14", 6);
    g_ret = (DWORD)&Back;
    BYTE* m = (BYTE*)0x5EF9E4; m[0] = 0xBB; *(DWORD*)(m + 1) = 7; m[5] = 0xFF; m[6] = 0x25; *(DWORD*)(m + 7) = (DWORD)&g_ret;
    InstallFdRoll();
    int bad = 0;

    static Ref suit[6]; static Data d[6]; static ItemX it[6];
    int lvls[6] = { 1, 7, 40, 120, 0, 20 };
    for (int i = 0; i < 6; i++) {
        suit[i].type = Pack(3, 1, 7, 1);
        for (int k = 0; k < 4; k++) { suit[i].req[k].t = -1; suit[i].req[k].lv = 0; }
        suit[i].req[0].t = 1; suit[i].req[0].lv = 90;            // character level 90 (ignored)
        suit[i].req[1].t = 2 + i % 3; suit[i].req[1].lv = (BYTE)lvls[i];
        d[i].ref = &suit[i]; it[i].d = &d[i];
    }
    suit[4].type = Pack(3, 1, 13, 4);                             // a Flag
    static WORD optJobStr = 603, optJobInt = 604, optStr = 595, optOther = 11;

    struct { WORD* opt; ItemX* item; LONG roll; int lo, hi; const char* n; } q[] = {
        { &optJobStr, &it[0], 1, 1, 1,  "job STR, job level 1 -> 1..1" },
        { &optJobInt, &it[1], 1, 1, 2,  "job INT, job level 7 -> 1..2" },
        { &optJobStr, &it[2], 1, 1, 10, "job STR, job level 40 -> 1..10" },
        { &optJobInt, &it[3], 1, 1, 10, "job INT, job level 120 -> 1..10" },
        { &optJobInt, &it[5], 1, 1, 4,  "job INT, job level 20 -> 1..4" },
        { &optJobInt, &it[3], 0, 10, 10, "job INT, level 120, random=0 -> 10" },
        { &optJobStr, &it[2], 0, 10, 10, "job STR, level 40, random=0 -> 10" },
        { &optJobStr, &it[4], 1, 10, 10, "job STR on a Flag -> original 10" },
        { &optJobStr, nullptr, 1, 10, 10, "job STR, esi = 0 -> original 10" },
        { &optStr,    &it[2], 0, 10, 10, "Gemini STR, random=0 -> original" },
        { &optOther,  &it[2], 1, 10, 10, "game blue 11 -> original" },
    };
    for (auto& x : q) {
        g_fdRoll = x.roll;
        int mn = 99, mx = -1; bool ok = true;
        for (int k = 0; k < 400; k++) {
            g_in_fn = (DWORD)&Value10; g_in_ebx = (DWORD)x.opt; g_in_esi = (DWORD)x.item; g_jump = 0x5EF9DE;
            RunVal();
            int v = (int)g_retEax;
            if (v < mn) mn = v; if (v > mx) mx = v;
            if (g_res != 7 || g_stack14 != g_retEax || g_esp - g_stubEsp != 0x40) ok = false;
        }
        ok = ok && mn == x.lo && mx == x.hi;
        printf("%-40s seen %d..%d %s\n", x.n, mn, mx, ok ? "ok" : "BAD");
        bad += !ok;
    }

    // job_tiers parsing
    char ini[MAX_PATH]; GetFullPathNameA("jt3_test.ini", MAX_PATH, ini, nullptr);
    struct { const char* v; LONG n; int lv40; const char* nm; } t[] = {
        { "10:3, 50:7 ,255:9", 3, 7, "custom tiers" },
        { "10:3,5:7", 3, 7, "falling levels ignored (kept)" },
        { "10:0", 3, 7, "max 0 ignored (kept)" },
        { "1:1,10:2,20:4,30:8,255:10", 5, 10, "default text" },
    };
    for (auto& x : t) {
        WritePrivateProfileStringA("flag_devil", "job_tiers", x.v, ini);
        FdLoadSettings(ini, false);
        bool ok = g_fdTierN == x.n && FdJobTier(40) == x.lv40;
        printf("%-40s n %ld tier(40) %d %s\n", x.nm, g_fdTierN, FdJobTier(40), ok ? "ok" : "BAD");
        bad += !ok;
    }
    DeleteFileA(ini);
    printf(bad ? "FAIL %d\n" : "ALL PASS\n", bad);
    return bad;
}
