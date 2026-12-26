// CTF key test (CtfKey.cpp). Maps the real SR_GameServer.exe at 0x480000 (like wheeltest), loads the DLL and clicks the
// key through the game's own code: click function 0x62F2E0 -> event 0x1C (0x786F40) -> CTF handler 0x729AC0 -> our check.
// Real game code: click, event dispatch, handler, name compare, distance (0x53CC60), error packet (0x5B6130), walk code.
// Fakes: the world / team lookups, "give the key", "give the flag", the network objects and the exe's heap.
// "ctfkeytest patches <dll>" only lists which bytes of the image a DLL changes (to compare two DLL versions).
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <share.h>

static BYTE g_image[0xE00000];
static BYTE* g_file = nullptr;
static int fails = 0, checks = 0;
static void Check(bool ok, const char* what) { ++checks; printf("%s  %s\n", ok ? "OK  " : "FAIL", what); if (!ok) ++fails; }

static bool MapExe()
{
    DWORD lo = (DWORD)g_image, hi = lo + sizeof(g_image);
    FILE* f = nullptr; fopen_s(&f, "C:\\Users\\Administrator\\Desktop\\Joymax_Bins\\GameServer\\GS1\\SR_GameServer.exe", "rb");
    if (!f) { printf("cannot open SR_GameServer.exe\n"); return false; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    g_file = (BYTE*)malloc(n); fread(g_file, 1, n, f); fclose(f);
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(g_file + ((IMAGE_DOS_HEADER*)g_file)->e_lfanew);
    DWORD base = nt->OptionalHeader.ImageBase;
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++) {
        DWORD va = base + s[i].VirtualAddress, len = min(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        if (va < lo || va + max(s[i].Misc.VirtualSize, len) > hi) { printf("section outside the array\n"); return false; }
        memcpy((void*)va, g_file + s[i].PointerToRawData, len);
    }
    DWORD old; VirtualProtect(g_image, sizeof(g_image), PAGE_EXECUTE_READWRITE, &old);
    return true;
}

static void Jmp(DWORD at, const void* to) { BYTE* p = (BYTE*)at; p[0] = 0xE9; *(LONG*)(p + 1) = (LONG)((DWORD)to - (at + 5)); }

// ---- what the fakes saw
struct Packet { WORD op; int len; BYTE data[64]; bool sent; };
static Packet g_pk[16]; static int g_pkn = 0;
static BYTE  g_msgs[16][0x1100];
static int   g_give = 0, g_flag = 0, g_vanish = 0, g_bad = 0, g_walkMsgs = 0, g_freed = 0;
static void *g_giveMgr, *g_givePlayer, *g_flagPlayer, *g_flagTarget;
static DWORD g_v1, g_v2; static float g_v3;
static BYTE  g_team = 0; static BYTE* g_match = nullptr; static int g_open[2];
static DWORD g_playerWorld = 7, g_targetWorld = 7;
static const char* g_code = "NPC_EVENT_FLAGWAR_MASTERKEY";
static BYTE  g_mgr[0x100];
static int   g_sessionResult = 1;

static int __fastcall Bad(void*, void*) { ++g_bad; return 0; }
static DWORD  __fastcall FPlayerKey(void*, void*) { return 0x77; }
static DWORD* __fastcall FPlayerWorld(void*, void*, DWORD* t) { *t = g_playerWorld; return t; }
static DWORD* __fastcall FTargetWorld(void*, void*, DWORD* t) { *t = g_targetWorld; return t; }
static int    __fastcall FYes(void*, void*) { return 1; }
static int    __fastcall FNo(void*, void*) { return 0; }
static DWORD  __fastcall FGid(void*, void*) { return 0x1234; }
static const char* __fastcall FName(void*, void*) { return g_code; }
static void   __fastcall FVanish(void*, void*, DWORD a, DWORD b, float c) { ++g_vanish; g_v1 = a; g_v2 = b; g_v3 = c; }
static void*  __fastcall FNewMsg(void*, void*, DWORD op)
{ Packet& p = g_pk[g_pkn]; p.op = (WORD)op; p.len = 0; p.sent = false; return g_msgs[g_pkn++]; }
static void   __fastcall FSend(void*, void*, void* m)
{ int i = (int)(((BYTE*)m - g_msgs[0]) / sizeof(g_msgs[0])); g_pk[i].sent = true; }
static void   __fastcall FWrite(void* m, void*, const void* d, int n)
{ int i = (int)(((BYTE*)m - g_msgs[0]) / sizeof(g_msgs[0])); memcpy(g_pk[i].data + g_pk[i].len, d, n); g_pk[i].len += n; }
static int    __fastcall FSessionIn(void*, void*, void* m)
{ int i = (int)(((BYTE*)m - g_msgs[0]) / sizeof(g_msgs[0])); g_pk[i].sent = true; ++g_walkMsgs; return g_sessionResult; }
static void   __fastcall FSessionFree(void*, void*, void*) { ++g_freed; }
static void   __fastcall FGive(void* mgr, void*, void* pl) { ++g_give; g_giveMgr = mgr; g_givePlayer = pl; }
static void   __fastcall FFlag(void*, void*, void* pl, void* t) { ++g_flag; g_flagPlayer = pl; g_flagTarget = t; }
static void*  __fastcall FMatchOf(void*, void*, DWORD wk) { return wk == 7 ? g_match : nullptr; }
static BYTE   __fastcall FTeamOf(void*, void*, DWORD key) { return key == 0x77 ? g_team : 0xFE; }
static BYTE   __fastcall FEventOn(void*, void*, DWORD, DWORD) { return 1; }
static unsigned __int64 __cdecl FTime() { return 5; }
static void*  __cdecl FNew(size_t n) { return malloc(n); }
static void   __cdecl FDelete(void* p) { free(p); }
static int    __fastcall FSelect(void*, void*, DWORD, void*, DWORD) { return 2; }     // 0x56CB60: stop the click after the event
static void*  __fastcall FPole(void*, void*, DWORD);

static void* g_pvt[0x900 / 4]; static void* g_tvt[0x900 / 4]; static void* g_svt[16];
static __declspec(align(16)) BYTE g_player[0x2A00], g_target[0x400], g_inst[0x100], g_state[0x20], g_matchObj[0x200], g_handler[0x30];
static void* g_session[4];
static void* __fastcall FPole(void*, void*, DWORD) { return g_target; }

// std::map<int, handler*> as the game builds it: node { left, parent, right, key, value, color, isnil }
struct Node { Node *l, *p, *r; int key; void* val; BYTE color, nil; };
static Node g_head[3], g_node;

static void Place(BYTE* o, WORD region, float x, float y, float z)
{ *(WORD*)(o + 0x80) = region; *(float*)(o + 0x84) = x; *(float*)(o + 0x88) = y; *(float*)(o + 0x8C) = z; }

static void Setup()
{
    *(void**)0xDAD10C = (void*)&lstrlenA; *(void**)0xDAD110 = (void*)&CompareStringA;
    Jmp(0x483390, &FWrite); Jmp(0x791750, &FGive); Jmp(0x791960, &FFlag); Jmp(0x78EAA0, &FMatchOf); Jmp(0x78E5D0, &FTeamOf);
    Jmp(0x787630, &FEventOn); Jmp(0xC14700, &FTime); Jmp(0xC72CF7, &FNew); Jmp(0xC72C73, &FDelete); Jmp(0x56CB60, &FSelect);
    *(void**)0x109DE30 = g_mgr;
    for (void*& v : g_pvt) v = (void*)&Bad;
    for (void*& v : g_tvt) v = (void*)&Bad;
    g_pvt[0x08 / 4] = (void*)&FPlayerKey;  g_pvt[0x14 / 4] = (void*)&FPlayerWorld; g_pvt[0x1C / 4] = (void*)&FYes;
    g_pvt[0x288 / 4] = (void*)&FNewMsg;    g_pvt[0x28C / 4] = (void*)&FSend;
    g_tvt[0x0C / 4] = (void*)&FGid;        g_tvt[0x14 / 4] = (void*)&FTargetWorld; g_tvt[0x20 / 4] = (void*)&FYes;
    g_tvt[0xE8 / 4] = (void*)&FName;       g_tvt[0x1F8 / 4] = (void*)&FVanish;
    *(void***)g_player = g_pvt; *(void***)g_target = g_tvt;
    *(BYTE**)(g_player + 0x34) = g_inst; *(int*)(g_inst + 0x20) = 621;
    *(BYTE**)(g_player + 0x30) = g_state;
    g_svt[4 / 4] = (void*)&FSessionIn; g_svt[0x14 / 4] = (void*)&FNewMsg; g_svt[0x18 / 4] = (void*)&FSessionFree;
    g_session[0] = g_svt; *(void**)(g_player + 0x184) = g_session;
    g_match = g_matchObj; *(int**)(g_matchObj + 4) = g_open; *(int**)(g_matchObj + 8) = g_open + 2;
    // the player's event registry (+0x3C): three empty maps, then the game's own OnSelectObj handler for event 0x1C
    BYTE* reg = g_player + 0x3C;
    for (int k = 0; k < 3; ++k) {
        g_head[k].l = g_head[k].p = g_head[k].r = &g_head[k]; g_head[k].color = 1; g_head[k].nil = 1;
        *(Node**)(reg + k * 12 + 8) = &g_head[k]; *(int*)(reg + k * 12 + 0xC) = 0;
    }
    __asm { mov ecx, offset g_handler }
    __asm { mov eax, 7292B0h }
    __asm { call eax }
    g_node.l = g_node.r = g_node.p = &g_head[0]; g_node.key = 0x1C; g_node.val = g_handler; g_node.color = 1; g_node.nil = 0;
    g_head[0].l = g_head[0].p = g_head[0].r = &g_node; *(int*)(reg + 0xC) = 1;
}

static void Reset() { g_pkn = 0; g_give = g_flag = g_vanish = g_bad = g_walkMsgs = g_freed = 0; g_givePlayer = g_giveMgr = nullptr; memset(g_pk, 0, sizeof(g_pk)); memset(g_msgs, 0, sizeof(g_msgs)); }

static bool g_regsOk = true;
// thiscall with stack arguments and a check that ebx/esi/edi/ebp/esp come back unchanged
static int CallThis(DWORD fn, void* self, int n, DWORD a, DWORD b)
{
    int r; DWORD before, after, x, y, z;
    __asm {
        push ebx
        push esi
        push edi
        mov ebx, 11111111h
        mov esi, 22222222h
        mov edi, 33333333h
        mov before, esp
        cmp n, 2
        jb one
        push b
    one:
        push a
        mov ecx, self
        mov eax, fn
        call eax
        mov after, esp
        mov esp, before
        mov r, eax
        mov x, ebx
        mov y, esi
        mov z, edi
        pop edi
        pop esi
        pop ebx
    }
    if (before != after || x != 0x11111111 || y != 0x22222222 || z != 0x33333333) g_regsOk = false;
    return r;
}

// the handler alone, with the event data the click function writes: player, target
static int Handler()
{
    BYTE ev[0x98] = { 0 };
    ev[4] = 1; *(BYTE**)(ev + 6) = g_player; *(BYTE**)(ev + 10) = g_target;
    *(DWORD*)(ev + 0x8C) = 0x80; *(DWORD*)(ev + 0x90) = 8;
    return CallThis(0x729AC0, g_handler, 1, (DWORD)ev, 0);
}
static void Click() { CallThis(0x62F2E0, g_player, 1, (DWORD)g_target, 0); }

static bool Is(int i, WORD op, const BYTE* d, int n) { return i < g_pkn && g_pk[i].sent && g_pk[i].op == op && g_pk[i].len == n && !memcmp(g_pk[i].data, d, n); }
static const BYTE kFar[3] = { 2, 4, 0 }, kNo[3] = { 2, 3, 0 }, kNotAllowed[2] = { 0xFF, 0x18 };
static bool Taken(int r) { return r == 0 && g_give == 1 && g_giveMgr == g_mgr && g_givePlayer == g_player && g_vanish == 1 && g_v1 == 3 && g_v2 == 0xFF && g_v3 == 0.0f && g_pkn == 0; }
static bool Refused(int r) { return r == 3 && g_give == 0 && g_flag == 0 && g_vanish == 0; }

static char g_dir[32] = "ctfkeytest";
static const char* In(const char* name) { static char s[4][96]; static int i = 0; i = (i + 1) & 3; sprintf_s(s[i], "%s\\%s", g_dir, name); return s[i]; }
static int InLog(const char* text)
{
    FILE* f = _fsopen(In("GS_silk.log"), "r", _SH_DENYNO); if (!f) return 0;
    char l[512]; int n = 0; while (fgets(l, sizeof(l), f)) if (strstr(l, text)) ++n;
    fclose(f); return n;
}

static void WriteIni(const char* ctf)
{
    FILE* f = nullptr; fopen_s(&f, In("dbghelp.ini"), "w");
    fprintf(f, "[silk]\nenabled=0\n[sql]\nconn=DRIVER={ODBC Driver 17 for SQL Server};SERVER=127.0.0.1,1;UID=x;PWD=x;\n[unique]\nhide_notice=0\n%s", ctf);
    fclose(f);
}

// a change of the ini while the server runs: wait until the DLL has read it
static bool LiveIni(const char* ctf)
{
    Sleep(50);                                                    // two saves in one clock tick have the same file time
    int n = InLog("Settings reloaded: enabled"); WriteIni(ctf);
    for (int i = 0; i < 100; ++i) { Sleep(200); if (InLog("Settings reloaded: enabled") > n) return true; }
    return false;
}

static void ListPatches()
{
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(g_file + ((IMAGE_DOS_HEADER*)g_file)->e_lfanew);
    IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < 2; i++) {
        DWORD va = nt->OptionalHeader.ImageBase + s[i].VirtualAddress, len = min(s[i].SizeOfRawData, s[i].Misc.VirtualSize);
        const BYTE* a = (const BYTE*)va; const BYTE* b = g_file + s[i].PointerToRawData;
        for (DWORD k = 0; k < len; ) {
            if (a[k] == b[k]) { ++k; continue; }
            DWORD e = k; while (e < len && (a[e] != b[e] || (e + 1 < len && a[e + 1] != b[e + 1]) || (e + 2 < len && a[e + 2] != b[e + 2]))) ++e;
            printf("patched %08lX\n", (va + k) & ~3UL); k = e;
        }
    }
}

int main(int argc, char** argv)
{
    if (!MapExe()) return 1;
    const char* mode = argc > 1 ? argv[1] : "";                    // "", "wrong <hex address>", "patches <dll> <folder> [ini]"
    if (!strcmp(mode, "wrong")) sprintf_s(g_dir, "ctfkeytest_%s", argv[2]);
    if (!strcmp(mode, "patches")) sprintf_s(g_dir, "%s", argv[3]);
    CreateDirectoryA(g_dir, nullptr);
    CopyFileA(!strcmp(mode, "patches") ? argv[2] : "..\\bin\\dbghelp.dll", In("dbghelp.dll"), FALSE);
    DeleteFileA(In("GS_silk.log"));
    WriteIni("");                                                 // an old ini without [ctf]: the built-in settings
    if (!strcmp(mode, "patches") && argc > 4) CopyFileA(argv[4], In("dbghelp.ini"), FALSE);
    if (!strcmp(mode, "wrong")) *(BYTE*)strtoul(argv[2], nullptr, 16) ^= 0x01;      // somebody else changed this code
    if (!LoadLibraryA(In("dbghelp.dll"))) { printf("LoadLibrary failed %lu\n", GetLastError()); return 1; }
    if (!strcmp(mode, "patches")) { ListPatches(); return 0; }
    if (!strcmp(mode, "wrong")) {
        char b[96]; sprintf_s(b, "other code at %s: nothing of the CTF part installed, said in the log", argv[2]);
        Check(*(BYTE*)0x729B4D != 0xE9 && *(BYTE*)0x729BA2 != 0xE9 && InLog("CTF key NOT installed: unexpected bytes") == 1, b);
        return fails ? 1 : 0;
    }
    Check(*(BYTE*)0x729B4D == 0xE9 && *(BYTE*)0x729BA2 == 0xE9, "both spots hooked");
    Setup();

    const WORD R = 0x8009;                                        // the CTF dungeon
    Place(g_target, R, 1314, 0, 255);                             // the key at the red base
    printf("-- the handler, no [ctf] in the ini (3 m, one key per team, walk)\n");
    struct { float x, z; bool ok; const char* t; } near_[] = {
        { 1314, 255, true, "on the key" }, { 1334, 255, true, "2.0 m away" }, { 1343.9f, 255, true, "2.99 m away" }, { 1344, 255, true, "exactly 3 m away" },
        { 1335, 276, true, "2.97 m diagonal" }, { 1344.5f, 255, false, "3.05 m away" }, { 1336, 277, false, "3.1 m diagonal" }, { 1414, 255, false, "10 m away (the screenshot)" },
        { 607, 200, false, "from the other base (71 m)" }, { 1314, 155, false, "10 m to the other side" } };
    for (auto& n : near_) {
        Reset(); Place(g_player, R, n.x, 0, n.z); int r = Handler();
        char b[160]; sprintf_s(b, "%s: %s", n.t, n.ok ? "taken" : "refused, told \"too far\", walks there");
        bool ok = n.ok ? Taken(r) && !g_walkMsgs : Refused(r) && g_pkn == 2 && Is(0, 0xB046, kFar, 3) && g_pk[1].op == 0x7021 && g_walkMsgs == 1;
        Check(ok && !g_bad, b);
        if (!n.ok) {                                              // where the walk goes: 1 m from the key, on the player's side
            const BYTE* d = g_pk[1].data; int px = *(int*)(d + 3), pz = *(int*)(d + 11);   // 01, region, x, y, z
            float dx = n.x - 1314, dz = n.z - 255, l = sqrtf(dx * dx + dz * dz);
            sprintf_s(b, "   walk request: %d bytes, region %04X, to %d / %d", g_pk[1].len, *(WORD*)(d + 1), px, pz);
            Check(g_pk[1].len == 15 && d[0] == 1 && *(WORD*)(d + 1) == R && fabs(px - (1314 + dx / l * 10)) <= 1 && fabs(pz - (255 + dz / l * 10)) <= 1, b);
        }
    }
    Reset(); Place(g_player, R, 1324, 60, 255); Check(Taken(Handler()), "1 m away, 6 m higher: taken (measured along the ground, like the flagpoles)");

    printf("-- the walk is the flagpoles' own walk\n");
    {
        Place(g_player, R, 1500, 12, 301); g_code = "NPC_EVENT_FLAGWAR_FLAGPOLE_RED"; Reset();
        BYTE save[5]; memcpy(save, (void*)0x78D120, 5); Jmp(0x78D120, &FPole);
        CallThis(0x78EDB0, g_mgr, 2, (DWORD)g_player, (DWORD)g_target);              // the game's own flagpole click
        memcpy((void*)0x78D120, save, 5);
        Packet pole = g_pk[0]; int n = g_pkn;
        g_code = "NPC_EVENT_FLAGWAR_MASTERKEY"; Reset(); Handler();
        Check(n == 1 && pole.op == 0x7021 && g_pkn == 2 && g_pk[1].op == 0x7021 && pole.len == g_pk[1].len && !memcmp(pole.data, g_pk[1].data, pole.len), "same walk request as a click on a flagpole from there");
        g_sessionResult = 0; Reset(); int r = Handler(); g_sessionResult = 1;
        Check(Refused(r) && g_walkMsgs == 1 && g_freed == 1, "walk request not accepted: message freed, still refused");
    }

    printf("-- whose key\n");
    Place(g_player, R, 1320, 0, 255);
    g_open[0] = 1; Reset(); { int r = Handler(); Check(Refused(r) && g_pkn == 1 && Is(0, 0x34B1, kNotAllowed, 2), "red clicks a second key next to it: refused (red's door is open already)"); }
    g_team = 1; Reset(); Check(Taken(Handler()), "blue without a key: taken");
    g_open[1] = 1; Reset(); Check(Refused(Handler()), "blue with its door open: refused");
    g_open[0] = g_open[1] = 0; g_team = 0xFF; Reset(); { int r = Handler(); Check(Refused(r) && Is(0, 0x34B1, kNotAllowed, 2), "a GM without a team: refused"); }
    g_team = 0; g_targetWorld = 8; Reset(); Check(Refused(Handler()), "another world: refused"); g_targetWorld = 7;
    g_match = nullptr; Reset(); Check(Refused(Handler()), "no match running: refused"); g_match = g_matchObj;
    *(int**)(g_matchObj + 4) = (int*)0x10; *(int**)(g_matchObj + 8) = (int*)0x18; Reset(); Check(Taken(Handler()), "unreadable match data: no crash, left to the game");
    *(int**)(g_matchObj + 4) = g_open; *(int**)(g_matchObj + 8) = g_open + 2;

    printf("-- the flag is as before\n");
    g_code = "NPC_EVENT_FLAGWAR_FLAG"; Place(g_player, R, 1914, 0, 255); Reset();
    { int r = Handler(); Check(r == 0 && g_flag == 1 && g_flagPlayer == g_player && g_flagTarget == g_target && !g_give && !g_vanish && !g_pkn, "flag from 60 m: goes to the game's own flag code"); }

    printf("-- the whole click (0x62F2E0)\n");
    g_code = "NPC_EVENT_FLAGWAR_MASTERKEY"; Place(g_player, R, 1414, 0, 255); Reset(); Click();
    Check(!g_give && !g_vanish && g_pkn == 3 && Is(0, 0xB046, kFar, 3) && g_pk[1].op == 0x7021 && Is(2, 0xB045, kNo, 3), "from 10 m: \"too far\", walk, click refused (0xB045 error 3); no key given");
    Place(g_player, R, 1330, 0, 255); Reset(); Click();
    Check(g_give == 1 && g_vanish == 1 && g_pkn >= 1 && !Is(0, 0xB046, kFar, 3) && g_pk[0].op == 0xB045, "from 1.6 m: key given, the click goes on as usual");

    printf("-- settings, live\n");
    struct { const char* ini; float x; int want; const char* t; } set[] = {
        { "[ctf]\nkey_radius=2.5\n", 1341, 3, "key_radius=2.5: 2.7 m refused" }, { "[ctf]\nkey_radius=2,5\nwalk=0\n", 1339, 0, "key_radius=2,5: 2.5 m taken" },
        { "[ctf]\nkey_radius=1\nwalk=0\n", 1328, 0, "key_radius=1 counts as 1.5: 1.4 m taken" }, { "[ctf]\nkey_radius=abc\nwalk=0\n", 1330, 3, "no number: keeps 1.5, 1.6 m refused" },
        { "[ctf]\nkey_radius=0\n", 1914, 0, "key_radius=0: 60 m taken (as before)" }, { "[ctf]\nkey_radius=3\nkey_once=off\nflag_radius=3\nwalk=no\n", 1320, 0, "key_once=off" } };
    for (auto& s : set) {
        bool live = LiveIni(s.ini); Reset(); Place(g_player, R, s.x, 0, 255); int r = Handler(); Check(live && r == s.want && !g_bad, s.t);
    }
    g_open[0] = 1; Reset(); Check(Taken(Handler()), "key_once=0: a second key can be taken"); g_open[0] = 0;
    Place(g_player, R, 1514, 0, 255); Reset(); { int r = Handler(); Check(Refused(r) && g_pkn == 1 && Is(0, 0xB046, kFar, 3), "walk=no: only the message"); }
    g_code = "NPC_EVENT_FLAGWAR_FLAG"; Reset(); { int r = Handler(); Check(Refused(r) && Is(0, 0xB046, kFar, 3), "flag_radius=3: flag from 20 m refused"); }
    Place(g_player, R, 1330, 0, 255); Reset(); { int r = Handler(); Check(r == 0 && g_flag == 1, "flag_radius=3: flag from 1.6 m goes to the game's own flag code"); }
    g_code = "NPC_EVENT_FLAGWAR_MASTERKEY"; g_open[0] = 1; Place(g_player, R, 1320, 0, 255);
    { bool live = LiveIni("[ctf]\nkey_once=maybe\n"); Reset(); Check(live && Taken(Handler()), "key_once=maybe: no change, still off"); }
    { bool live = LiveIni("[ctf]\nkey_once=Yes\nwalk=on\n"); Reset(); Check(live && Refused(Handler()), "key_once=Yes: on again, a second key refused"); }
    g_open[0] = 0; Place(g_player, R, 1514, 0, 255); Reset(); Check(Refused(Handler()) && g_walkMsgs == 1, "walk=on: walks again");
    { bool live = LiveIni("[job]\nmonster_exp_hunter=0\n[ctf]\nkey_radius=3\n"); const BYTE* j = (const BYTE*)0x5BD598;
      Check(live && InLog("needs a GameServer restart") == 1 && j[0] == 0xE8 && 0x5BD59D + *(LONG*)(j + 1) == 0x810780, "[job] switched on later: not hooked, the log says it needs a restart"); }
    Check(g_regsOk, "registers and stack unchanged after every call");
    Sleep(1500);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
