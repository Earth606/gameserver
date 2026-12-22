// Runs the v7.1 job suit hooks (FlagDevilBlues.cpp) at their real addresses with stub code around them.
#define _CRT_RAND_S
#include <stdlib.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
static void Log(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
#include "../src/FlagDevilBlues.cpp"

static BYTE g_big[0x800000];                      // the test image covers 0x5E0000..0x600000
static DWORD g_esp, g_stubEsp, g_res, g_ret, g_jump, g_retEax;
static DWORD g_in_eax, g_in_edi, g_in_ebx, g_in_esi, g_type;

__declspec(naked) static void Back()
{
    __asm {
        mov g_res, ebx              // stubs put their marker in ebx
        mov g_retEax, eax
        mov g_stubEsp, esp
        mov esp, g_esp
        popad
        ret
    }
}

static void Marker(DWORD at, DWORD marker)   // mov ebx, marker / jmp [g_ret]
{
    BYTE* p = (BYTE*)at;
    p[0] = 0xBB; *(DWORD*)(p + 1) = marker;
    p[5] = 0xFF; p[6] = 0x25; *(DWORD*)(p + 7) = (DWORD)&g_ret;
}

static int __stdcall IsJob() { return 1; }
static int __stdcall NotJob() { return 0; }

// Request reader: [esp] = saved esi, [esp+4] ret, [esp+8] item, [esp+0xC] type.
__declspec(naked) static void RunReq()
{
    __asm {
        pushad
        mov g_esp, esp
        push g_type
        push 0x1234                 // item
        push 0                      // return address slot
        push 0                      // saved esi
        mov eax, g_in_eax
        jmp dword ptr [g_jump]
    }
}

__declspec(naked) static void RunDeg()
{
    __asm {
        pushad
        mov g_esp, esp
        mov eax, g_in_eax
        mov edi, g_in_edi
        mov ebx, g_in_ebx
        mov esi, g_in_esi
        jmp dword ptr [g_jump]
    }
}

struct Str { DWORD alloc; char buf[16]; DWORD size, cap; };
struct Ref { BYTE pad[0x2A4]; Str desc; };
struct Data { BYTE pad[0x18]; Ref* ref; };
struct ItemX { BYTE pad[0x34]; Data* d; };

int main()
{
    BYTE* r = (BYTE*)0x5E0000;
    DWORD oldp;
    if ((BYTE*)g_big > r || (BYTE*)g_big + sizeof(g_big) < r + 0x20000 || !VirtualProtect(r, 0x20000, PAGE_EXECUTE_READWRITE, &oldp)) {
        printf("0x5E0000 not inside the test image (big %p)\n", g_big); return 2; }
    memset(r, 0xCC, 0x20000);
    memcpy((void*)0x5E96F2, "\xFF\xD0\x83\xF8\x01\x74\xE7", 7);
    memcpy((void*)0x5EF7EB, "\x3B\xC7\x0F\x85\x8E\x00\x00\x00", 8);
    g_ret = (DWORD)&Back;
    Marker(0x5E96E0, 1);   // refuse 0x5408
    Marker(0x5E96F9, 2);   // go on
    Marker(0x5EF7F3, 3);   // degree ok
    Marker(0x5EF881, 4);   // degree bad 0x540F
    InstallFdJobSuits();
    int bad = 0;

    struct { DWORD fn, type; LONG on, job; DWORD want; const char* n; } q[] = {
        { (DWORD)&NotJob, 4, 1, 4, 2, "not a job suit -> on" },
        { (DWORD)&IsJob,  4, 1, 4, 2, "job suit, type 4 -> on" },
        { (DWORD)&IsJob,  5, 1, 4, 1, "job suit, type 5 (other enchant) -> 0x5408" },
        { (DWORD)&IsJob,  0x400, 1, 4, 1, "job suit, 4 only in byte 1 -> 0x5408" },
        { (DWORD)&IsJob,  4, 0, 4, 1, "job suit, enabled=0 -> 0x5408" },
        { (DWORD)&IsJob,  4, 1, 0, 1, "job suit, job_max=0 -> 0x5408" },
    };
    for (auto& x : q) {
        g_fdOn = x.on; g_fdJob = x.job; g_in_eax = x.fn; g_type = x.type; g_jump = 0x5E96F2;
        RunReq();
        DWORD used = g_esp - g_stubEsp;
        bool ok = g_res == x.want && used == 16;
        printf("%-46s res %u stack %u %s\n", x.n, g_res, used, ok ? "ok" : "BAD");
        bad += !ok;
    }
    g_fdOn = 1; g_fdJob = 4;

    static Ref gem, other; static Data dg, dor; static ItemX ig, io;
    static char heap[] = "MATTR_GEMINI_STR";
    *(char**)gem.desc.buf = heap; gem.desc.cap = 31;
    strcpy_s(other.desc.buf, "MATTR_STR"); other.desc.cap = 15;
    dg.ref = &gem; dor.ref = &other; ig.d = &dg; io.d = &dor;
    static Ref jobs; static Data dj; static ItemX ij;
    static char heapJ[] = "MATTR_GEMINI_JOB_STR";
    *(char**)jobs.desc.buf = heapJ; jobs.desc.cap = 31;
    dj.ref = &jobs; ij.d = &dj;
    static DWORD slotG[2] = { 0, (DWORD)&ig }, slotO[2] = { 0, (DWORD)&io }, slotJ[2] = { 0, (DWORD)&ij };
    // target items: a job suit 3/1/7/1 with trader level 40, and a Flag 3/1/13/4
    struct Tgt { BYTE pad[0x80]; DWORD type; BYTE pad2[0xB4 - 0x84]; DWORD lv[8]; };
    static Tgt tj, tf; static Data dtj, dtf; static ItemX suit, flag;
    tj.type = (3 << 4) | (1 << 10) | (7 << 16) | (1 << 24); tj.lv[0] = 2; tj.lv[1] = 40;
    tf.type = (3 << 4) | (1 << 10) | (13 << 16) | (4 << 24);
    dtj.ref = (Ref*)&tj; dtf.ref = (Ref*)&tf; suit.d = &dtj; flag.d = &dtf;
    struct { DWORD eax, edi; DWORD* slot; ItemX* tgt; LONG on, job8; DWORD want; const char* n; } d[] = {
        { 1, 1, slotO, &flag, 1, 0, 3, "degree equal, normal stone -> ok" },
        { 3, 1, slotO, &flag, 1, 0, 4, "degree 3 vs 1, normal stone -> 0x540F" },
        { 3, 1, slotG, &flag, 1, 0, 3, "degree 3 vs 1, Gemini stone, Flag -> ok" },
        { 3, 1, slotG, &flag, 0, 0, 4, "degree 3 vs 1, Gemini, enabled=0 -> 0x540F" },
        { 1, 1, slotG, &suit, 1, 0, 4, "Flag/Devil stone on a job suit -> 0x540F" },
        { 3, 1, slotG, &suit, 1, 0, 4, "same, degree 3 vs 1 -> 0x540F" },
        { 3, 1, slotG, &suit, 1, 1, 3, "same, job_flag_devil_stones=1 -> ok" },
        { 1, 1, slotG, &suit, 0, 0, 3, "same, enabled=0, degree equal -> ok (game)" },
        { 3, 1, slotJ, &suit, 1, 0, 3, "Job STR stone on a job suit -> ok" },
        { 1, 1, slotO, &suit, 1, 0, 3, "normal stone, job suit, degree equal -> ok" },
    };
    for (auto& x : d) {
        g_fdOn = x.on; g_fdJob8 = x.job8; g_in_esi = (DWORD)x.tgt;
        g_in_eax = x.eax; g_in_edi = x.edi; g_in_ebx = (DWORD)x.slot; g_jump = 0x5EF7EB;
        RunDeg();
        bool ok = g_res == x.want && g_esp == g_stubEsp && g_retEax == x.eax;
        printf("%-50s res %u stack %u eax %u %s\n", x.n, g_res, g_esp - g_stubEsp, g_retEax, ok ? "ok" : "BAD");
        bad += !ok;
    }
    printf(bad ? "FAIL %d\n" : "ALL PASS\n", bad);
    return bad;
}
