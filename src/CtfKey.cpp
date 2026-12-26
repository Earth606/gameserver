// CTF key (v7.6): the key can only be taken by a player who stands on it. Included by GsSilk.cpp.
//
// The problem: in Capture the Flag (world 29) each team is locked in its own base until somebody takes the key that
// one of its monsters dropped. The key is an NPC object (NPC_EVENT_FLAGWAR_MASTERKEY) and the GameServer gives it to
// whoever CLICKS it, from any distance and through every wall. An enemy could click it from outside: the key was
// gone, the enemy's (already open) door was "opened" again and the other team stayed locked in.
//
// SR_GameServer.exe (GS1..GS4, image base 0x480000), 10 game units = 1 m:
//   0x62F2E0  thiscall(player, target): a player clicks an object (client packet 0x7045). It raises event 0x1C on the
//             player; when a handler returns 3 the click is refused (client: 0xB045 error 3, nothing is selected, so
//             the next click is sent again).
//   0x729AC0  thiscall(handler, event): the CTF world's handler of that event (FLAG_WORLD_EVENT_HANDLERS::OnSelectObj,
//             vtable 0x00DE86BC). Its locals: [esp+4] = target, [esp+8] = player.
//     0x729B4D  the target is the key:  0x791750(manager, player) gives it to the player's team, then it vanishes.
//               This is the only call to 0x791750.
//     0x729BA2  the target is the flag: 0x791960(manager, player, target); that only looks for a wall in between.
//   0x53CC60  thiscall(object, other, float dist) -> 1 when both are in the same world and not further apart than
//             dist, measured along the ground. The game's own check for the flagpoles (0x78EF04, 15 units).
//   0x78EF11  inside the flagpole click 0x78EDB0: the player is too far from the pole, so the server makes the
//             character walk to it (its own 0x7021 request to a spot 1 m from the pole). CtfWalkTo below enters here.
//   match+4   int[]: 1 = this team's key was taken = its door is open (set at 0x7917BD, read by the door check
//             0x790A80). A team whose door is open has no use for a key: a second one is always the other team's.
//   0x5B6130  thiscall(player, WORD opcode, WORD code): sends "opcode, 02, code" to the player.
//             0xB046 code 4 is the client's own text "The object is too far."
//   0x34B1 FF 18 is the CTF's own refusal (used for a wall in front of the flag): "The behavior is not allowed."
//
// Settings (dbghelp.ini, live): [ctf] key_radius= (metres, 0 = off) key_once= walk= flag_radius= (metres, 0 = off)

static const DWORD kCtfKeyAt     = 0x00729B4D;
static const BYTE  kCtfKeyCode[] = { 0x8B,0x4C,0x24,0x08, 0x51,                       // mov ecx,[esp+8] / push ecx
                                     0xE8,0x19,0xD0,0xD6,0xFF, 0x8B,0xC8,             // call 0x496B70 / mov ecx,eax
                                     0xE8,0xF2,0x7B,0x06,0x00 };                      // call 0x791750
static const DWORD kCtfKeyLen    = 5;
static const DWORD kCtfFlagAt    = 0x00729BA2;
static const BYTE  kCtfFlagCode[] = { 0x8B,0x4C,0x24,0x04, 0x8B,0x54,0x24,0x08,       // mov ecx,[esp+4] / mov edx,[esp+8]
                                     0x51, 0x52, 0xE8,0xBF,0xCF,0xD6,0xFF, 0x8B,0xC8, // push ecx / push edx / call 0x496B70
                                     0xE8,0xA8,0x7D,0x06,0x00 };                      // call 0x791960
static const DWORD kCtfFlagLen   = 8;
static const DWORD kIsNear       = 0x0053CC60;
static const BYTE  kIsNearCode[] = { 0x83,0xEC,0x28, 0x53,0x56,0x57, 0x8B,0x7C,0x24,0x38, 0x8B,0x07, 0x8B,0x50,0x14 };
static const DWORD kSendError    = 0x005B6130;
static const BYTE  kSendErrorCode[] = { 0x56, 0x8B,0xF1, 0x8B,0x4C,0x24,0x08, 0x8B,0x06, 0x8B,0x90,0x88,0x02,0x00,0x00, 0x57 };
static const DWORD kPoleClick    = 0x0078EDB0;   // the frame CtfWalkTo copies
static const BYTE  kPoleClickCode[] = { 0x83,0xEC,0x50, 0x53, 0x56, 0x8B,0x74,0x24,0x5C, 0x85,0xF6, 0x57, 0x8B,0xD9 };
static const DWORD kPoleWalk     = 0x0078EF11;
static const BYTE  kPoleWalkCode[] = { 0x8B,0x86,0x84,0x00,0x00,0x00, 0x8B,0x8E,0x88,0x00,0x00,0x00,
                                       0x8B,0x96,0x8C,0x00,0x00,0x00, 0x89,0x44,0x24,0x24 };

static volatile LONG g_ctfKeyRadius  = 30;       // game units (10 = 1 m), 0 = no limit
static volatile LONG g_ctfFlagRadius = 0;
static volatile LONG g_ctfKeyOnce    = 1;
static volatile LONG g_ctfWalk       = 1;

typedef int  (__thiscall* IsNearFn)(void* obj, void* other, float dist);
typedef void (__thiscall* SendErrorFn)(void* player, DWORD opcode, DWORD code);

enum { CTF_OK = 0, CTF_FAR, CTF_HAS_KEY, CTF_NO_TEAM, CTF_FAULT };

// Metres along the ground, the same way 0x53CC60 measures (only for the log).
static float CtfMetresApart(BYTE* a, BYTE* b)
{
    WORD ra = *(WORD*)(a + 0x80), rb = *(WORD*)(b + 0x80);
    if ((ra ^ rb) & 0x8000) return 9999.0f;
    float dx = *(float*)(a + 0x84) - *(float*)(b + 0x84), dz = *(float*)(a + 0x8C) - *(float*)(b + 0x8C);
    if (!(ra & 0x8000)) {
        dx += (float)(((int)(ra & 0xFF) - (int)(rb & 0xFF)) * 1920);
        dz += (float)(((int)(ra >> 8) - (int)(rb >> 8)) * 1920);
    }
    return sqrtf(dx * dx + dz * dz) / 10.0f;
}

// The player's team in the running match (0 red, 1 blue, -1 none) and whether that team's door is open already.
static int CtfTeamOf(void* player, bool* open)
{
    *open = false;
    void* mgr = *(void**)kCtfMgrPtr;
    DWORD wkey = SafeWorldKey(player);
    if (!mgr || !wkey) return -1;
    BYTE* match = (BYTE*)((MatchOfFn)kMatchOf)(mgr, wkey);
    if (!match) return -1;
    BYTE team = ((TeamOfFn)kTeamOf)(match, ((KeyFn)VFn(player, kVtKey))(player));
    int* first = *(int**)(match + 4);
    int* last  = *(int**)(match + 8);
    if (!first || (int)team >= last - first) return -1;          // 0xFF = no team (the game would write past the list)
    *open = first[team] != 0;
    return team;
}

static int CtfCheck(BYTE* player, BYTE* target, bool key, LONG radius, float* metres, int* team)
{
    __try {
        *metres = CtfMetresApart(player, target);
        if (radius > 0 && !((IsNearFn)kIsNear)(target, player, (float)radius)) return CTF_FAR;
        if (!key) return CTF_OK;
        bool open = false;
        *team = CtfTeamOf(player, &open);
        if (*team < 0) return CTF_NO_TEAM;
        return g_ctfKeyOnce && open ? CTF_HAS_KEY : CTF_OK;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return CTF_FAULT; }
}

// Enters the game's flagpole click 0x78EDB0 behind its checks, at "too far: walk there". Same frame, same registers
// (esi = player, edi = target, ebx = 0); the game's code cleans up and returns with ret 8.
__declspec(naked) static void __stdcall CtfWalkTo(void* /*player*/, void* /*target*/)
{
    __asm {
        sub esp, 50h
        push ebx
        push esi
        mov esi, [esp + 5Ch]
        push edi
        mov edi, [esp + 64h]
        push ebp
        xor ebp, ebp
        xor ebx, ebx
        mov eax, 0078EF11h
        jmp eax
    }
}

static void CtfRefuse(BYTE* player, BYTE* target, int why)
{
    __try {
        if (why == CTF_FAR) {
            ((SendErrorFn)kSendError)(player, 0xB046, 4);        // "The object is too far."
            if (g_ctfWalk) CtfWalkTo(player, target);
            return;
        }
        void* msg = ((NewMsgFn)VFn(player, kVtNewMsg))(player, 0x34B1);
        if (!msg) return;
        BYTE a = 0xFF, b = 0x18;                                 // "The behavior is not allowed."
        ((MsgWriteFn)kMsgWrite)(msg, &a, 1);
        ((MsgWriteFn)kMsgWrite)(msg, &b, 1);
        ((SendMsgFn)VFn(player, kVtSendMsg))(player, msg);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static int CtfCharId(BYTE* player)
{
    __try {
        BYTE* inst = *(BYTE**)(player + kOffInstance);
        return inst ? *(int*)(inst + kOffCharId) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

// Game thread. 0 = go on as without the DLL, 1 = refused.
static int __cdecl OnCtfTake(BYTE* player, BYTE* target, int key)
{
    LONG radius = key ? g_ctfKeyRadius : g_ctfFlagRadius;
    if (radius <= 0 && !(key && g_ctfKeyOnce)) return 0;
    float metres = 0;
    int team = -1;
    int why = CtfCheck(player, target, key != 0, radius, &metres, &team);
    if (why == CTF_FAULT) { QueueLog("CTF key: the check faulted, left to the game"); return 0; }

    const char* what = key ? "key" : "flag";
    const char* side = team == 0 ? "red" : team == 1 ? "blue" : "no";
    static DWORD lastLog = 0;                                    // a player who keeps clicking: one line a second
    DWORD now = GetTickCount();
    bool logNow = now - lastLog >= 1000;
    if (why == CTF_OK) {
        if (key) QueueLog("CTF key: CharID %d (%s team) took it from %.1f m", CtfCharId(player), side, metres);
        else if (logNow) {                                       // the game itself still looks for a wall in between
            lastLog = now;
            QueueLog("CTF flag: CharID %d clicked it from %.1f m, near enough", CtfCharId(player), metres);
        }
        return 0;
    }
    if (logNow) {
        lastLog = now;
        if (why == CTF_FAR)
            QueueLog("CTF %s: CharID %d refused, %.1f m away (limit %.1f m)", what, CtfCharId(player), metres, radius / 10.0f);
        else if (why == CTF_HAS_KEY)
            QueueLog("CTF key: CharID %d (%s team) refused, that team has its key already", CtfCharId(player), side);
        else
            QueueLog("CTF key: CharID %d refused, not in a team", CtfCharId(player));
    }
    CtfRefuse(player, target, why);
    return 1;
}

static BYTE* g_ctfKeyTramp  = nullptr;
static BYTE* g_ctfFlagTramp = nullptr;

// Both spots: nothing pushed yet, [esp+4] = target, [esp+8] = player (pushad + pushfd = 36 bytes).
// Refused = the handler's own way out (0x729BF0) with result 3.
#define CTF_HOOK(name, isKey, tramp)                 \
    __declspec(naked) static void name()             \
    {                                                \
        __asm { pushad }                             \
        __asm { pushfd }                             \
        __asm { mov eax, [esp + 36 + 4] }            \
        __asm { mov ecx, [esp + 36 + 8] }            \
        __asm { push isKey }                         \
        __asm { push eax }                           \
        __asm { push ecx }                           \
        __asm { call OnCtfTake }                     \
        __asm { add esp, 12 }                        \
        __asm { test eax, eax }                      \
        __asm { jnz refuse }                         \
        __asm { popfd }                              \
        __asm { popad }                              \
        __asm { jmp dword ptr [tramp] }              \
        __asm { refuse: }                            \
        __asm { popfd }                              \
        __asm { popad }                              \
        __asm { mov eax, 3 }                         \
        __asm { pop esi }                            \
        __asm { add esp, 8 }                         \
        __asm { ret 4 }                              \
    }
CTF_HOOK(CtfKeyHook,  1, g_ctfKeyTramp)
CTF_HOOK(CtfFlagHook, 0, g_ctfFlagTramp)

static bool CtfSame(DWORD at, const BYTE* code, size_t n)
{
    __try { return memcmp((void*)at, code, n) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool CtfPatch(DWORD at, DWORD len, void* hook, BYTE** tramp)
{
    BYTE* t = (BYTE*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t) return false;
    memcpy(t, (void*)at, len);
    t[len] = 0xE9;
    *(DWORD*)(t + len + 1) = (at + len) - (DWORD)(t + len + 5);
    *tramp = t;
    BYTE patch[16];
    memset(patch, 0x90, sizeof(patch));
    patch[0] = 0xE9;
    *(DWORD*)(patch + 1) = (DWORD)hook - (at + 5);
    DWORD old;
    if (!VirtualProtect((void*)at, len, PAGE_EXECUTE_READWRITE, &old)) return false;
    memcpy((void*)at, patch, len);
    VirtualProtect((void*)at, len, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, len);
    return true;
}

// "3", "2.5" or "2,5" (metres) -> game units. A missing line or no number keeps the current value.
static LONG CtfUnits(const char* ini, const char* name, LONG cur)
{
    char s[32];
    GetPrivateProfileStringA("ctf", name, "", s, sizeof(s), ini);
    for (char* p = s; *p; ++p) if (*p == ',') *p = '.';
    char* end = s;
    double m = strtod(s, &end);
    if (end == s) return cur;
    if (!(m > 0)) return 0;
    if (m < 1.5) m = 1.5;                                        // the flagpoles' limit; less could lock both teams in
    if (m > 1000) m = 1000;
    return (LONG)(m * 10 + 0.5);
}

// 1 / 0, also on / off, yes / no, true / false. Anything else keeps the current value.
static LONG CtfSwitch(const char* ini, const char* name, LONG cur)
{
    char s[16];
    GetPrivateProfileStringA("ctf", name, "", s, sizeof(s), ini);
    switch (tolower((BYTE)s[0])) {
    case '1': case 'y': case 't': return 1;
    case '0': case 'n': case 'f': return 0;
    case 'o': return tolower((BYTE)s[1]) == 'n';
    }
    return cur;
}

static void CtfKeyLoadSettings(const char* ini, bool first)
{
    LONG key  = CtfUnits(ini, "key_radius", g_ctfKeyRadius);
    LONG flag = CtfUnits(ini, "flag_radius", g_ctfFlagRadius);
    LONG once = CtfSwitch(ini, "key_once", g_ctfKeyOnce);
    LONG walk = CtfSwitch(ini, "walk", g_ctfWalk);
    if (first || key != g_ctfKeyRadius || flag != g_ctfFlagRadius || once != g_ctfKeyOnce || walk != g_ctfWalk)
        Log("CTF key: key_radius=%.1f m%s key_once=%ld walk=%ld flag_radius=%.1f m%s", key / 10.0, key ? "" : " (off)",
            once, walk, flag / 10.0, flag ? "" : " (off)");
    InterlockedExchange(&g_ctfKeyRadius, key);
    InterlockedExchange(&g_ctfFlagRadius, flag);
    InterlockedExchange(&g_ctfKeyOnce, once);
    InterlockedExchange(&g_ctfWalk, walk);
}

static void InstallCtfKey()
{
    bool key  = CtfSame(kCtfKeyAt, kCtfKeyCode, sizeof(kCtfKeyCode));
    bool flag = CtfSame(kCtfFlagAt, kCtfFlagCode, sizeof(kCtfFlagCode));
    bool help = CtfSame(kIsNear, kIsNearCode, sizeof(kIsNearCode)) && CtfSame(kSendError, kSendErrorCode, sizeof(kSendErrorCode));
    bool walk = CtfSame(kPoleClick, kPoleClickCode, sizeof(kPoleClickCode)) && CtfSame(kPoleWalk, kPoleWalkCode, sizeof(kPoleWalkCode));
    if (!key || !flag || !help || !walk) {
        Log("CTF key NOT installed: unexpected bytes (key %d, flag %d, helpers %d, walk %d)", key, flag, help, walk);
        return;
    }
    if (!CtfPatch(kCtfKeyAt, kCtfKeyLen, (void*)&CtfKeyHook, &g_ctfKeyTramp)) { Log("CTF key NOT installed: no memory"); return; }
    if (!CtfPatch(kCtfFlagAt, kCtfFlagLen, (void*)&CtfFlagHook, &g_ctfFlagTramp)) { Log("CTF key installed (0x%08X), flag not", kCtfKeyAt); return; }
    Log("CTF key installed (v7.6): key 0x%08X, flag 0x%08X", kCtfKeyAt, kCtfFlagAt);
}
