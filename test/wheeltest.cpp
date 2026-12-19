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
static int g_fakeRand = 0;
static int __cdecl FakeRand() { return g_fakeRand++ % 100; }   // 0..99 in turn: server roll chance c works (c+1)%
// fake wheel object: this+8 -> inv; inv+0x25AE item, +0x25BA stone; item+0x34 -> x; x+0x18 -> ref; ref+0x10 = codename
// item vtable +0x434 = ItemDBID (fake: the 8 bytes at item+0x38); item+0x34 -> x: x+0x58 = lines + 1; stone ref +0x2E0 = kind
static unsigned __int64 __fastcall FakeDbId(BYTE* self, void*) { return *(unsigned __int64*)(self + 0x38); }
static void* g_itemVt[300];
static BYTE* FakeItem(const char* name)
{
    BYTE* ref = (BYTE*)calloc(1, 0x300); BYTE* x = (BYTE*)calloc(1, 0x80); BYTE* item = (BYTE*)calloc(1, 0x40);
    g_itemVt[0x434 / 4] = (void*)&FakeDbId; *(void***)item = g_itemVt;
    size_t n = strlen(name);
    if (n < 16) { memcpy(ref + 0x14, name, n + 1); *(DWORD*)(ref + 0x28) = 15; }
    else { char* d = _strdup(name); *(char**)(ref + 0x14) = d; *(DWORD*)(ref + 0x28) = (DWORD)n; }
    *(DWORD*)(ref + 0x24) = (DWORD)n;
    *(BYTE**)(x + 0x18) = ref; *(BYTE**)(item + 0x34) = x;
    return item;
}
static void* FakeWheel(const char* item, const char* stone)
{
    BYTE* self = (BYTE*)calloc(1, 0x20); BYTE* inv = (BYTE*)calloc(1, 0x2600);
    *(BYTE**)(self + 8) = inv;
    if (item) *(BYTE**)(inv + 0x25AE) = FakeItem(item);
    if (stone) *(BYTE**)(inv + 0x25BA) = FakeItem(stone);
    return self;
}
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
    Jmp(0xC72EB7, (void*)&FakeRand);

    CreateDirectoryA("wheeltest", nullptr);
    CopyFileA("..\\bin\\dbghelp.dll", "wheeltest\\dbghelp.dll", FALSE);
    DeleteFileA("wheeltest\\GS_silk.log");
    DeleteFileA("wheeltest\\pitytest.txt");
    FILE* ini = nullptr; fopen_s(&ini, "wheeltest\\dbghelp.ini", "w");
    fprintf(ini, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n"
                 "[unique]\nhide_notice=0\n"
                 "[wheel]\nlines_legend=0,0,0,0,0,0,0,0,0,10000\nlines_rare=5000,5000\n"
                 "options=MATTR_STR:300, MATTR_DUR:0, MATTR_EVADE_BLOCK:200, bad\n"
                 "values_str=1,1,1,1,1,5\nlog=0\n"
                 "options_weapon=MATTR_STR:0\nmax_same=1\nkeep_lines=2\ngrade_star=legend\n"
                 "[wheel:ITEM_CH_SWORD_11_*]\nsuccess=25\nlines_legend=10000\n"
                 "[wheel:ITEM_CH_SWORD_11_A_RARE]\nlines_legend=0,10000\n"
                 "[wheel:ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_N_HOLD]\nsuccess=100\noptions=MATTR_STR:0\nkeep_lines=0\n"
                 "[wheel:ITEM_CH_BOW_*]\nenabled=0\n"
                 "[wheel:ITEM_SHORT]\nsuccess=0\n"
                 "[pity]\nfortune_chest=MATTR_STR:8:300:250\nfile=pitytest.txt\n"
                 "[wheel:ITEM_PITY_*]\nmax_same=0\noptions=\noptions_weapon=\n"
                 "[wheel:ITEM_FULL_*]\nline_count=6\nforce=MATTR_STR, MATTR_STR,MATTR_INT,*,MATTR_CRITICAL\n"
                 "amount_MATTR_STR=max\namount_str=1\namount_int=8\namount_MATTR_HR=3-6\namount_dura=20-30\namount_er=bad\n");
    fclose(ini);
    if (!LoadLibraryA("wheeltest\\dbghelp.dll")) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }

    const BYTE* v2 = (const BYTE*)0x5EDB45;
    Check(*(BYTE*)0x5ED914 == 0xE8 && CallTarget(0x5ED914) != 0x5ECCF0, "line count call redirected");
    Check(*(BYTE*)0x5ED9D2 == 0xE8 && CallTarget(0x5ED9D2) != 0x5ECDB0, "option call redirected");
    Check(*(BYTE*)0x5EDA2A == 0xE8, "value call 1 redirected");
    Check(v2[0] == 0x8B && v2[1] == 0xCE && v2[2] == 0xE8 && CallTarget(0x5EDB47) == CallTarget(0x5EDA2A), "value call 2 = mov ecx,esi / call same hook");
    Check(*(BYTE*)0x5ED810 == 0xE9 && *(BYTE*)0x5ED815 == 0x90 && *(BYTE*)0x5ED816 == 0x90, "wheel entry hooked (jmp + 2 nop)");
    BYTE* stub = (BYTE*)CallTarget(0x5ED810);
    Check(stub[0] == 0x51 && stub[1] == 0x51 && stub[2] == 0xE8 && stub[7] == 0x83 && stub[10] == 0x59 && stub[11] == 0x6A &&
          !memcmp(stub + 11, "\x6A\xFF\x68\x2B\xD2\xCC\x00", 7) && stub[18] == 0xE9 && CallTarget((DWORD)stub + 18) == 0x5ED817,
          "entry stub: push ecx / push ecx / call WheelBegin / add esp,4 / pop ecx / push -1 / push / jmp 0x5ED817");
    typedef void (__cdecl* Begin1Fn)(void*);
    Begin1Fn begin1 = (Begin1Fn)CallTarget((DWORD)stub + 2);
    void* plain = FakeWheel(nullptr, nullptr);
    auto begin = [&]() { begin1(plain); };
    const BYTE* rl = (const BYTE*)0x5E7913;
    Check(rl[0] == 0x56 && rl[1] == 0xFF && rl[2] == 0x74 && rl[3] == 0x24 && rl[4] == 0x18 && rl[5] == 0xE8 && rl[10] == 0x85 && rl[11] == 0xC0 &&
          rl[12] == 0x0F && rl[13] == 0x85 && 0x5E7913 + 18 + *(LONG*)(rl + 14) == 0x5E79A5 && rl[18] == 0x90 && rl[19] == 0x8B,
          "success roll 0x5E7913: push esi / push [esp+18] / call / test / jnz 0x5E79A5 / nop (next: mov eax,[esi+8])");
    typedef int (__stdcall* SuccessFn)(void*, int);
    SuccessFn success = (SuccessFn)CallTarget(0x5E7913 + 5);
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
    // --- v6.2: [wheel:CODENAME] sections and success=
    begin(); Check(count(nullptr, nullptr, 2, 1) == 11, "no item -> [wheel] (legend 11 lines)");
    { int ok = 0; for (int i = 0; i < 1000; i++) ok += success(plain, 100); Check(ok == 1000, "[wheel] no success= -> server roll, chance 100 always works"); }
    { int ok = 0; g_fakeRand = 0; for (int i = 0; i < 1000; i++) ok += success(plain, 49); Check(ok == 500, "server roll keeps rand()%100 <= chance (49 -> 50%)"); }
    void* swA = FakeWheel("ITEM_CH_SWORD_11_A_RARE", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_01");
    void* swB = FakeWheel("ITEM_CH_SWORD_11_B_RARE", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_01");
    begin1(swA); Check(count(nullptr, nullptr, 2, 1) == 3, "[wheel:ITEM_CH_SWORD_11_A_RARE] exact beats ITEM_CH_SWORD_11_* (3 lines)");
    begin1(swB); Check(count(nullptr, nullptr, 2, 1) == 2, "[wheel:ITEM_CH_SWORD_11_*] matches ITEM_CH_SWORD_11_B_RARE (2 lines)");
    Check(*(WORD*)0x5ED926 == 0x9090, "item section inherits keep_lines=2 from [wheel]");
    { int ok = 0; for (int i = 0; i < 20000; i++) ok += success(swB, 100); printf("      SWORD_11 success=25: %.1f%%\n", ok / 200.0);
      Check(Near(ok / 200.0, 25, 1.5), "success=25 -> ~25% even with stone chance 100"); }
    { int ok = 0; for (int i = 0; i < 2000; i++) ok += success(swA, 100); Check(Near(ok / 20.0, 100, 0.01), "exact section without success= -> server (always)"); }
    void* hold = FakeWheel("ITEM_EU_TSTAFF_10_A_RARE", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_N_HOLD");
    begin1(hold);
    Check(*(WORD*)0x5ED926 == 0x18EB, "stone section keep_lines=0 -> jnz becomes jmp (EB 18)");
    { int st = 0, du = 0; for (int i = 0; i < 20000; i++) { memset(str, 0, sizeof(str)); begin1(hold); pick(nullptr, nullptr, 0x01010000, str);
        const char* nm = *(DWORD*)(str + 0x18) >= 16 ? *(const char**)(str + 4) : (const char*)(str + 4); st += !strcmp(nm, "MATTR_STR"); du += !strcmp(nm, "MATTR_DUR"); }
      Check(st == 0 && du > 0, "stone section options=MATTR_STR:0 replaces [wheel] options (STR never, DUR back to normal)"); }
    { int ok = 0; for (int i = 0; i < 2000; i++) ok += success(hold, 5); Check(ok == 2000, "stone section success=100 -> always, even with chance 5"); }
    void* sword_hold = FakeWheel("ITEM_CH_SWORD_11_C_RARE", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_N_HOLD");
    begin1(sword_hold); Check(count(nullptr, nullptr, 2, 1) == 2, "item section beats stone section");
    void* bow = FakeWheel("ITEM_CH_BOW_11_C_RARE", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_01");
    begin1(bow); { int b0 = g_fakeCount; Check(count(nullptr, nullptr, 2, 1) == 5 && g_fakeCount == b0 + 1, "[wheel:ITEM_CH_BOW_*] enabled=0 -> server roll");
      Check(*(WORD*)0x5ED926 == 0x1875, "enabled=0 -> keep rule back to the server's (75 18)"); }
    void* shortw = FakeWheel("ITEM_SHORT", "ITEM_X");
    { int ok = 0; for (int i = 0; i < 2000; i++) ok += success(shortw, 100); Check(ok == 0, "short codename (inline string) [wheel:ITEM_SHORT] success=0 -> never"); }
    BYTE* broken = (BYTE*)calloc(1, 0x20); *(BYTE**)(broken + 8) = (BYTE*)0x10;
    begin1(broken); Check(count(nullptr, nullptr, 2, 1) == 11, "bad pointers -> no crash, [wheel]");

    // --- v6.3: line_count, force, amount_
    void* full = FakeWheel("ITEM_FULL_SWORD", "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_01");
    auto nameOf = [&](BYTE* sb) { return *(DWORD*)(sb + 0x18) >= 16 ? *(const char**)(sb + 4) : (const char*)(sb + 4); };
    begin1(full); Check(count(nullptr, nullptr, 2, 1) == 6 && count(nullptr, nullptr, 0, 0) == 6, "line_count=6 -> 6 lines for every grade");
    {
        bool ok1 = true, ok4 = true, okv = true; int crit = 0;
        static DWORD slist[6] = { 1, 2, 3, 4, 6, 7 };
        DWORD sobj[8] = { 0x00E02E54, 0x00737472, 0, 0, 0, (DWORD)slist, (DWORD)(slist + 6), 0 };
        for (int r = 0; r < 500; r++) {
            begin1(full); char got[5][24] = {};
            for (int k = 0; k < 5; k++) {
                memset(str, 0, sizeof(str)); pick(nullptr, nullptr, 0x01010000, str); strcpy_s(got[k], nameOf(str));
                if (k == 0 && value(sobj, nullptr) != 7) okv = false;          // STR line: amount_MATTR_STR=max
            }
            ok1 = ok1 && !strcmp(got[0], "MATTR_STR") && !strcmp(got[1], "MATTR_STR") && !strcmp(got[2], "MATTR_INT");
            ok4 = ok4 && strcmp(got[3], "MATTR_STR") && strcmp(got[3], "MATTR_INT");   // * -> usual rules (max_same=1)
            crit += !strcmp(got[4], "MATTR_CRITICAL");
        }
        Check(ok1, "force=MATTR_STR,MATTR_STR,MATTR_INT -> lines 1-3 exactly that (2x STR although max_same=1)");
        Check(ok4, "force * -> usual rules (not STR / INT again with max_same=1)");
        Check(crit == 0, "force MATTR_CRITICAL not possible for the part (fake has none) -> picked as usual, no hang");
        Check(okv, "amount_MATTR_STR=max after a STR pick -> 7 (highest of 1,2,3,4,6,7)");
        begin1(full);
        Check(value(sobj, nullptr) == 1, "STR value without a pick before it (one-line wheel) -> amount_str=1 (FourCC)");
        DWORD iobj[8] = { 0x00E02E54, 0x00696E74, 0, 0, 0, (DWORD)slist, (DWORD)(slist + 6), 0 };
        Check(value(iobj, nullptr) == 8, "amount_int=8 -> 8 (a number is used as it is, even if not in the list)");
        DWORD hobj[8] = { 0x00E02E54, 0x00006872, 0, 0, 0, (DWORD)slist, (DWORD)(slist + 6), 0 };
        bool inr = true; int h3 = 0, h6 = 0;
        for (int i = 0; i < 3000; i++) {
            memset(str, 0, sizeof(str));
            do { begin1(full); for (int k = 0; k < 4; k++) { memset(str, 0, sizeof(str)); pick(nullptr, nullptr, 0x01010000, str); } } while (strcmp(nameOf(str), "MATTR_HR"));
            DWORD v = value(hobj, nullptr); inr = inr && (v == 3 || v == 4 || v == 6); h3 += v == 3; h6 += v == 6;
        }
        Check(inr && h3 > 800 && h6 > 800, "amount_MATTR_HR=3-6 -> only list values 3, 4, 6 (even)");
        DWORD dobj[8] = { 0x00E02E54, 0x64757261, 0, 0, 0, (DWORD)slist, (DWORD)(slist + 6), 0 };
        bool dr = true; for (int i = 0; i < 2000; i++) { begin1(full); DWORD v = value(dobj, nullptr); dr = dr && v >= 20 && v <= 30; }
        Check(dr, "amount_dura=20-30 with no list value in range -> any number 20..30");
        begin1(plain);
        int v7 = 0; for (int i = 0; i < 6000; i++) v7 += value(sobj, nullptr) == 7;
        Check(Near(v7 / 60.0, 50, 2.5), "[wheel] without amount_ -> values_str weights still used");
    }

    // --- v6.4: pity counter (Wheel of Fortune, 11-line chests; test window 251..300)
    {
        auto pityWheel = [&](const char* item, int kind, int lines, unsigned __int64 id) {
            BYTE* self = (BYTE*)FakeWheel(item, "ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_N_HOLD");
            BYTE* inv = *(BYTE**)(self + 8);
            BYTE* it = *(BYTE**)(inv + 0x25AE); BYTE* st = *(BYTE**)(inv + 0x25BA);
            *(unsigned __int64*)(it + 0x38) = id;
            *(BYTE*)(*(BYTE**)(it + 0x34) + 0x58) = (BYTE)(lines + 1);
            *(DWORD*)(*(BYTE**)(*(BYTE**)(st + 0x34) + 0x18) + 0x2E0) = (DWORD)kind;
            return (void*)self;
        };
        auto spin = [&](void* w, DWORD key, int lines) {   // returns STR lines of one spin
            begin1(w); int n = 0;
            for (int k = 0; k < lines; k++) { memset(str, 0, sizeof(str)); pick(nullptr, nullptr, key, str); n += !strcmp(nameOf(str), "MATTR_STR"); }
            return n;
        };
        const DWORD chest = 0x01030000, head = 0x01010000;
        int hitAt[64] = {}, worstBefore = 0, maxOther = 0, early = 0, wrongHit = 0, natural7 = 0;
        for (int i = 0; i < 60; i++) {
            char nm[40]; sprintf_s(nm, "ITEM_PITY_CHEST_%d", i);
            void* w = pityWheel(nm, 2, 11, 1000000000000ull + i);
            for (int s = 1; s <= 301; s++) {
                int n = spin(w, chest, 11);
                if (n >= 8) { if (n != 8) wrongHit++; if (s <= 250) early++; hitAt[i] = s; break; }
                if (n > maxOther) maxOther = n;
                natural7 += n == 7;
            }
        }
        int inWin = 0, at300 = 0, lo = 999, hi = 0;
        for (int i = 0; i < 60; i++) { inWin += hitAt[i] >= 251 && hitAt[i] <= 300; at300 += hitAt[i] == 300; if (hitAt[i] < lo) lo = hitAt[i]; if (hitAt[i] > hi) hi = hitAt[i]; }
        printf("      pity: 60 chests hit at spins %d..%d, %d at 300, max STR without a hit %d (7 seen %d times)\n", lo, hi, at300, maxOther, natural7);
        Check(inWin == 60 && !early, "every chest hits inside 251..300, none before");
        Check(wrongHit == 0, "a hit is exactly 8 x MATTR_STR (never 9, 10, 11)");
        Check(maxOther <= 7 && natural7 > 0, "without a hit at most 7 STR (fake picks STR 20%: natural 8+ is blocked)");
        int firstHalf = 0; for (int i = 0; i < 60; i++) firstHalf += hitAt[i] <= 275;
        Check(firstHalf >= 18 && firstHalf <= 42, "hits spread over the window (about half by 275)");
        // the file holds the count; editing it moves the counter (read every spin)
        void* w = pityWheel("ITEM_PITY_CHEST_X", 2, 11, 777ull);
        for (int s = 0; s < 10; s++) spin(w, chest, 11);
        auto countOf = [&](unsigned __int64 id) {
            FILE* pf = nullptr; int found = -1; fopen_s(&pf, "wheeltest\\pitytest.txt", "r");
            if (pf) { unsigned __int64 k; int n; while (fscanf_s(pf, "%I64u %d", &k, &n) == 2) if (k == id) found = n; fclose(pf); }
            return found;
        };
        Check(countOf(777) == 10 && countOf(1000000000000ull) == 0, "file: 10 spins -> 10; a chest after its hit -> 0");
        {
            FILE* pf = nullptr; fopen_s(&pf, "wheeltest\\pitytest.txt", "a"); fprintf(pf, "888 299\r\n"); fclose(pf);
            void* w8 = pityWheel("ITEM_PITY_CHEST_Y", 2, 11, 888ull);
            Check(spin(w8, chest, 11) == 8 && countOf(888) == 0, "file says 299 (restart / other GameServer) -> spin 300 is the hit, back to 0");
        }
        void* hd = pityWheel("ITEM_PITY_HEAD", 2, 11, 999ull);  spin(hd, head, 11);
        void* fa = pityWheel("ITEM_PITY_CHEST_F", 1, 11, 1001ull); spin(fa, chest, 11);
        void* ten = pityWheel("ITEM_PITY_CHEST_T", 2, 10, 1002ull); spin(ten, chest, 10);
        void* noid = pityWheel("ITEM_PITY_CHEST_N", 2, 11, 0ull);
        int nmax = 0; for (int s = 0; s < 400; s++) { int n = spin(noid, chest, 11); if (n > nmax) nmax = n; }
        Check(countOf(999) < 0 && countOf(1001) < 0 && countOf(1002) < 0, "head / Wheel of Fate / 10-line chest -> not counted");
        Check(countOf(0) < 0 && nmax <= 7, "chest without an ItemDBID -> not counted, still at most 7 STR");
        int nat8 = 0; void* hf = pityWheel("ITEM_PITY_HEAD2", 2, 11, 1003ull);
        for (int s = 0; s < 20000; s++) nat8 += spin(hf, head, 11) >= 8;
        printf("      head piece (not in the rule): 8+ STR %d times in 20000 spins (natural)\n", nat8);
        Check(nat8 > 0, "items outside the rule keep the server's own rolls (8+ STR can come)");
    }

    printf(fails ? "\nFAILED (%d)\n" : "\nALL OK\n", fails);
    return fails;
}
