// Runs the v7.0 job suit hooks at their real addresses with stub code around them.
#define _CRT_RAND_S
#include <stdlib.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
static void Log(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); }
#include "../src/FlagDevilBlues.cpp"

static BYTE g_big[0x400000];
static DWORD g_esp, g_stubEsp, g_res, g_ret, g_top0, g_top40;
static DWORD g_regs[8];

// Every stub ends here: remember eax, esp and [esp], [esp+0x40]; go back to the driver's stack.
__declspec(naked) static void Back()
{
    __asm {
        mov g_res, eax
        mov g_stubEsp, esp
        mov eax, [esp]
        mov g_top0, eax
        mov eax, [esp + 0x40]
        mov g_top40, eax
        mov esp, g_esp
        popad
        ret
    }
}

static void Stub(DWORD at, DWORD marker)
{
    BYTE* p = (BYTE*)at;
    p[0] = 0x81; p[1] = 0xF8; *(DWORD*)(p + 2) = 0;            // cmp eax,0 (harmless filler)
    p[6] = 0xB8; *(DWORD*)(p + 7) = marker;                    // mov eax, marker (skipped for value stub)
    p[11] = 0xFF; p[12] = 0x25; *(DWORD*)(p + 13) = (DWORD)&g_ret;
}

static DWORD g_in_esi, g_in_edi, g_in_eax, g_in_ecx, g_jump;
static DWORD g_frame[0x40];

// Degree: frame has 2 dwords (ebx, edi saved by the function).
__declspec(naked) static void RunDegree()
{
    __asm {
        pushad
        mov g_esp, esp
        push 0x1111
        push 0x2222
        mov esi, g_in_esi
        mov edi, g_in_edi
        mov eax, g_in_eax
        jmp dword ptr [g_jump]
    }
}

// Same-blue: a 0x60-byte frame copied from g_frame (string at +0x1C, unwind slot at +0x40).
__declspec(naked) static void RunFrame()
{
    __asm {
        pushad
        mov g_esp, esp
        sub esp, 0x60
        mov edi, esp
        lea esi, g_frame
        mov ecx, 0x18
        rep movsd
        mov eax, g_in_eax
        mov ecx, g_in_ecx
        mov esi, g_in_esi
        jmp dword ptr [g_jump]
    }
}

static int __stdcall FakeValue() { return 5; }

struct Str { DWORD alloc; char buf[16]; DWORD size, cap; };
struct Ref { BYTE pad[0x2A4]; Str desc; };
struct Data { BYTE pad[0x18]; Ref* ref; };
struct ItemX { BYTE pad[0x34]; Data* d; };

int main()
{
    BYTE* r = (BYTE*)0x5F0000;
    DWORD oldp;
    if ((BYTE*)g_big > r || (BYTE*)g_big + sizeof(g_big) < r + 0x10000 || !VirtualProtect(r, 0x10000, PAGE_EXECUTE_READWRITE, &oldp)) {
        printf("0x5F0000 not inside the test image (big %p)\n", g_big); return 2; }
    memset(r, 0xCC, 0x10000);
    memcpy((void*)0x5F3312, "\x3B\xF8\x74\x17\x5F", 5);
    memcpy((void*)0x5F340C, "\x3B\xC1\x74\x24\x89\x4C\x24\x40", 8);
    memcpy((void*)0x5F36BA, "\xFF\xD0\x68\xA8\x01\x00\x00", 7);
    g_ret = (DWORD)&Back;
    *(BYTE*)0x5F332D = 0xB8; *(DWORD*)0x5F332E = 1; *(WORD*)0x5F3332 = 0x25FF; *(DWORD*)0x5F3334 = (DWORD)&g_ret;
    *(BYTE*)0x5F3317 = 0xB8; *(DWORD*)0x5F3318 = 2; *(WORD*)0x5F331C = 0x25FF; *(DWORD*)0x5F331E = (DWORD)&g_ret;
    *(BYTE*)0x5F3434 = 0xB8; *(DWORD*)0x5F3435 = 3; *(WORD*)0x5F3439 = 0x25FF; *(DWORD*)0x5F343B = (DWORD)&g_ret;
    *(BYTE*)0x5F3414 = 0xB8; *(DWORD*)0x5F3415 = 4; *(WORD*)0x5F3419 = 0x25FF; *(DWORD*)0x5F341B = (DWORD)&g_ret;
    *(WORD*)0x5F36C1 = 0x25FF; *(DWORD*)0x5F36C3 = (DWORD)&g_ret;   // value: keep eax
    InstallFdJobSuits();
    int bad = 0;

    // fake enchant object: this+8 -> ctx, ctx+0x25BA -> stone item
    static BYTE ctx[0x2600]; static Ref gem, other; static Data dg, dor; static ItemX ig, io;
    static char heap[] = "MATTR_GEMINI_STR";
    *(char**)gem.desc.buf = heap; gem.desc.cap = 31;
    strcpy_s(other.desc.buf, "MATTR_STR"); other.desc.cap = 15;
    dg.ref = &gem; dor.ref = &other; ig.d = &dg; io.d = &dor;
    BYTE thisObj[16] = {}; *(BYTE**)(thisObj + 8) = ctx;

    struct { DWORD edi, eax; ItemX* stone; DWORD want, wantEsp; const char* n; } d[] = {
        { 3, 3, &io, 1, 8, "degree equal, normal stone -> ok" },
        { 3, 1, &io, 2, 4, "degree differs, normal stone -> 0x5429 (edi popped)" },
        { 3, 1, &ig, 1, 8, "degree differs, Gemini stone -> ok" },
    };
    for (auto& x : d) {
        *(ItemX**)(ctx + 0x25BA) = x.stone;
        g_in_esi = (DWORD)thisObj; g_in_edi = x.edi; g_in_eax = x.eax; g_jump = 0x5F3312;
        RunDegree();
        DWORD used = g_esp - g_stubEsp;
        bool ok = g_res == x.want && used == x.wantEsp;
        printf("%-52s res %u stack %u %s\n", x.n, g_res, used, ok ? "ok" : "BAD");
        bad += !ok;
    }
    g_fdOn = 0; *(ItemX**)(ctx + 0x25BA) = &ig; g_in_edi = 3; g_in_eax = 1; RunDegree();
    printf("%-52s res %u %s\n", "enabled=0, Gemini, degree differs -> 0x5429", g_res, g_res == 2 ? "ok" : "BAD"); bad += g_res != 2; g_fdOn = 1;

    // same blue: string object at frame+0x1C
    struct { DWORD eax; const char* s; DWORD want; const char* n; } h[] = {
        { 0xFFFFFFFF, "MATTR_STR", 3, "blue not on the suit -> ok" },
        { 2, "MATTR_STR", 4, "blue on the suit, normal stone -> 0x542A" },
        { 2, "MATTR_GEMINI_HP", 3, "blue on the suit, Gemini stone -> ok (re-roll)" },
    };
    for (auto& x : h) {
        memset(g_frame, 0, sizeof(g_frame));
        Str* s = (Str*)((BYTE*)g_frame + 0x1C);
        strcpy_s(s->buf, x.s); s->cap = 15;
        g_in_eax = x.eax; g_in_ecx = 0xFFFFFFFF; g_jump = 0x5F340C;
        RunFrame();
        bool ok = g_res == x.want && g_esp - g_stubEsp == 0x60 && (x.want != 4 || g_top40 == 0xFFFFFFFF);
        printf("%-52s res %u stack %u [esp+40] %08X %s\n", x.n, g_res, g_esp - g_stubEsp, g_top40, ok ? "ok" : "BAD");
        bad += !ok;
    }

    // value: esi -> word ID, eax -> function returning the max (5)
    static WORD idGem = 597, idOther = 10;
    int lo = 99, hi = 0;
    for (int i = 0; i < 200; i++) {
        memset(g_frame, 0, sizeof(g_frame));
        g_in_esi = (DWORD)&idGem; g_in_eax = (DWORD)&FakeValue; g_jump = 0x5F36BA;
        RunFrame();
        if ((int)g_res < lo) lo = g_res; if ((int)g_res > hi) hi = g_res;
        if (g_top0 != 0x1A8 || g_esp - g_stubEsp != 0x64) { bad++; printf("value stack BAD %08X %u\n", g_top0, g_esp - g_stubEsp); break; }
    }
    printf("%-52s range %d..%d %s\n", "Gemini blue 597 rolled (max 5)", lo, hi, lo == 1 && hi == 5 ? "ok" : "BAD"); bad += !(lo == 1 && hi == 5);
    g_in_esi = (DWORD)&idOther; g_in_eax = (DWORD)&FakeValue; RunFrame();
    printf("%-52s %u %s\n", "other blue keeps the max", g_res, g_res == 5 ? "ok" : "BAD"); bad += g_res != 5;

    printf(bad ? "FAIL %d\n" : "ALL PASS\n", bad);
    return bad;
}
