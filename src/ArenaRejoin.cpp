// ArenaRejoin (v3): the GameServer only READS each Capture the Flag player's team and writes it to SQL.
// No teleport from the DLL any more (v1/v2 moved players themselves; v1 looped). The SQL rejoin of
// _RE\proposed\arena_ctf_rejoin reads the team table and sends a rejoining player to their own base.
// (Both CTF bases are in region -32759, so the SQL side can't tell the teams apart by region, and
// Vanguard's _ShardManagerCTF_Participants_Qualified was empty in the tests: team "?".)
//
// Included at the end of GsSilk.cpp (uses its Log / QueueLog / SqlOpen / g_dbc / g_q). The silk code is
// not changed.
//
// SR_GameServer.exe (GS1..GS8, image base 0x480000):
//   CGameWorld_Flag vtable 0x00DE855C: +0x38 Enter 0x729CB0 thiscall(world, a1, player) ret 8.
//   The CTF timer: event object vtable 0x00DE8698, entry +4 = 0x72A1E0 thiscall(obj, event) ret 4
//     (the game's CTF respawns and flag timers run there).
//   *(0x0109DE30) CTF manager; 0x78EAA0 thiscall(mgr, worldKey) -> the match (0 when none);
//   0x78E5D0 thiscall(match, charKey) -> team byte (0 red, 1 blue, 0xFF none);
//   0x53FE50 cdecl(charKey) -> player or 0.
//   Player (CGObjPC, vtable 0x00DD5ADC): +0x08 charKey; +0x14 (out) -> world key;
//     +0x34 CInstancePC* -> +0x20 CharID (the same CharID read as the silk code).
//
// How:
//   - Enter (vtable entry swapped): after the game's Enter, the player's key and world are put on a list.
//   - The CTF timer (vtable entry swapped): after the game's own run, from 2 s after entering, a listed
//     player still in that world with a running match is asked for their team (the game's own call).
//     Team 0 / 1 -> (CharID, team) goes to the worker thread. No team yet -> asked again next run, up
//     to 20 s.
//   - The worker thread runs EXEC SILKROAD_R_EVENTS.dbo._x_CtfTeam_Set @CharID, @Team (same SQL login as
//     the silk read; it needs EXECUTE on that one proc). Only changes are sent.
//   - v3.1: only CGObjPC objects are asked for their key. v3 asked every object that entered the CTF world,
//     monsters included; on a monster that call is IGObj::GetJID, which logs "## Illegal ##" and makes the
//     game write a dump file each time.
//   - v3.1-v5.3 hooked CTF over = CGameSJ_FlagWorld::End (0x7DD6F0, vtable entry 0x00DF4034). Removed in v5.4:
//     Vanguard's GameServer.dll replaces that entry after us and calls 0x7DD6F0 directly, so it never ran.
//     The SQL side (_GameServerOnFlagWorldFinish) empties _x_CtfTeam.
//   - Every call into the game is inside __try: a fault skips that player (logged), never the server.
// Settings (GS_silk.ini, live): [rejoin] ctf=1 (0 = off; the hooks stay, they just do nothing).

static volatile LONG g_ctfFix = 1;

static const DWORD kFlagVtable    = 0x00DE855C;
static const DWORD kSlotEnter     = 0x38;
static const DWORD kTimerSlot     = 0x00DE8698 + 4;   // the CTF timer's vtable entry
static const DWORD kFlagEnter     = 0x00729CB0;
static const DWORD kFlagUpdate    = 0x0072A1E0;
static const DWORD kCtfMgrPtr     = 0x0109DE30;
static const DWORD kMatchOf       = 0x0078EAA0;
static const DWORD kTeamOf        = 0x0078E5D0;
static const DWORD kPlayerByKey   = 0x0053FE50;
static const DWORD kVtKey = 0x08, kVtWorldKey = 0x14;
// Battle Arena (v4): same idea, own table _x_BaTeam.
//   CGameWorld_BattleArena vtable 0x00DE7C1C: +0x38 Enter 0x7271E0 thiscall(world, a1, player) ret 8.
//   *(0x0109E660) Battle Arena manager; 0x7C6840 thiscall(mgr, worldKey) -> the arena (0 when none), ret 4;
//   0x7B7E90 thiscall(arena, charKey) -> team byte (0 = A gate, 1 = B gate, 0xFF none), ret 4.
//   (Both are the calls the arena's own respawn makes before 0x7BE440 picks the A / B gate.)
//   End 0x7DB9F0 thiscall(obj, arg) ret 4, the End of every Battle Arena schedule class
//   (CGame_BattleArenaSchedule / Random / Party / Guild / Job / JobWar / EventGhost): 7 vtable entries.
static const DWORD kBaVtable      = 0x00DE7C1C;
static const DWORD kBaEnter       = 0x007271E0;
static const DWORD kBaMgrPtr      = 0x0109E660;
static const DWORD kBaArenaOf     = 0x007C6840;
static const DWORD kBaTeamOf      = 0x007B7E90;
static const DWORD kBaEnd         = 0x007DB9F0;
static const DWORD kBaEndSlots[7] = { 0x00DF3B0C, 0x00DF410C, 0x00DF41EC, 0x00DF42CC, 0x00DF43A4, 0x00DF4484, 0x00DF4564 };
static volatile LONG g_baOn = 1;          // [rejoin] ba=

// v5: putting a rejoining player back INTO the match. The ShardManager's "enter arena" message (handler
// 0x7C8810) does three things; the rejoin's Vanguard teleport only did the first, so the player came back
// without suit and without team:
//   1. 0x7C8750 thiscall(mgr, key, WORD wk[2], team) ret 0xC: teleport to the team gate (called once, 0x7C88D3);
//   2. 0x7B7E60 thiscall(arena, key, team) ret 8: the arena's team list (inserts key -> team);
//   3. 0x521B70 thiscall(*(0x01042130), player, 0xEF, 3, (wk[0] << 16) | team, 0) ret 0x14: the arena event
//      to the player (suit / team on the character).
// The DLL repeats 2 and 3 for a player who enters an arena world NOT through 1 (the rejoin teleport).
static const DWORD kBaEnterArena  = 0x007C8750;
static const DWORD kBaEnterCall   = 0x007C88D3;   // the one call to it: E8 rel32
static const DWORD kBaAddMember   = 0x007B7E60;
static const DWORD kEventMgrPtr   = 0x01042130;
static const DWORD kPostEvent     = 0x00521B70;
static volatile LONG g_baJoin = 1;        // [rejoin] ba_join=

struct OwnEntry { DWORD key, tick; };
struct BaSeen { DWORD key; DWORD wkey; BYTE team; DWORD tick; void* obj; };   // game thread only
static BaSeen g_baSeen[128];
static OwnEntry g_baOwn[64];
static int g_baOwnNext = 0;

static const DWORD kAskAfterMs    = 2000;   // first team question this long after Enter
static const DWORD kGiveUpMs      = 20000;  // no team by then -> forget the player

typedef void* (__cdecl*    PlayerByKeyFn)(DWORD key);
typedef void* (__thiscall* MatchOfFn)(void* mgr, DWORD worldKey);
typedef BYTE  (__thiscall* TeamOfFn)(void* match, DWORD key);
typedef DWORD (__thiscall* KeyFn)(void* player);
typedef DWORD* (__thiscall* WorldKeyFn)(void* obj, DWORD* tmp);
typedef int   (__thiscall* EnterFn)(void* world, DWORD a1, void* player);
typedef int   (__thiscall* TimerFn)(void* obj, DWORD event);

static void* VFn(void* obj, DWORD off) { return *(void**)(*(BYTE**)obj + off); }

// ---- game thread only (Enter and the CTF timer run on the game thread)
struct Pending { DWORD key; DWORD wkey; DWORD tick; };
static Pending g_pend[64];

// ---- game thread -> worker thread (under g_q)
struct TeamWrite { int charId; int team; int kind; };   // kind 0 = CTF, 1 = Battle Arena
static TeamWrite g_tq[64];
static int g_tqn = 0;
static volatile LONG g_clearReq = 0;   // bit 1 = CTF ended, bit 2 = Battle Arena ended: empty that table (worker)

static void QueueTeam(int charId, int team, int kind)
{
    EnterCriticalSection(&g_q);
    bool queued = false;
    for (int i = 0; i < g_tqn; ++i)
        if (g_tq[i].charId == charId && g_tq[i].kind == kind) { g_tq[i].team = team; queued = true; break; }
    if (!queued && g_tqn < 64) { g_tq[g_tqn++] = { charId, team, kind }; queued = true; }
    LeaveCriticalSection(&g_q);
    if (!queued) QueueLog("%s team: queue full, CharID %d not written", kind ? "Arena" : "CTF", charId);
}

static DWORD SafeWorldKey(void* player)
{
    __try {
        DWORD tmp = 0;
        DWORD* k = ((WorldKeyFn)VFn(player, kVtWorldKey))(player, &tmp);
        return k ? *k : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static void NoteEnter(void* player)
{
    if (!g_ctfFix || !player) return;
    DWORD key = 0;
    __try {
        if (*(DWORD*)player != kPlayerVtable) return;      // monsters / NPCs: never ask them (IGObj::GetJID dump)
        key = ((KeyFn)VFn(player, kVtKey))(player);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return; }
    if (!key) return;
    DWORD now = GetTickCount(), wkey = SafeWorldKey(player);
    Pending* slot = nullptr;
    for (Pending& p : g_pend) {
        if (p.key == key) { slot = &p; break; }
        if (!slot && (!p.key || now - p.tick > kGiveUpMs)) slot = &p;
    }
    if (!slot) { QueueLog("CTF team: list full, key %lu not read", key); return; }
    *slot = { key, wkey, now };
}

// 1 = team read (charId, team set), 0 = not yet (ask again), -1 = drop (gone / other world / fault)
static int ReadTeam(DWORD key, DWORD wkey, int* charId, int* team)
{
    __try {
        void* mgr = *(void**)kCtfMgrPtr;
        if (!mgr || !wkey) return -1;
        void* player = ((PlayerByKeyFn)kPlayerByKey)(key);
        if (!player) return -1;                                  // logged off
        if (*(DWORD*)player != kPlayerVtable) return -1;         // not a player character
        if (SafeWorldKey(player) != wkey) return -1;             // already somewhere else
        void* match = ((MatchOfFn)kMatchOf)(mgr, wkey);
        if (!match) return 0;                                    // match not set up yet
        BYTE t = ((TeamOfFn)kTeamOf)(match, key);
        if (t > 1) return 0;                                     // no team yet
        BYTE* inst = *(BYTE**)((BYTE*)player + kOffInstance);
        if (!inst) return -1;
        int cid = *(int*)(inst + kOffCharId);
        if (cid <= 0) return -1;
        *charId = cid; *team = t;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -2; }
}

static void RunPending()
{
    if (!g_ctfFix) return;
    DWORD now = GetTickCount();
    for (Pending& p : g_pend) {
        if (!p.key) continue;
        if (now - p.tick > kGiveUpMs) {
            QueueLog("CTF team: key %lu got no team within %lu s (GM or spectator?) - nothing written", p.key, kGiveUpMs / 1000);
            p.key = 0; continue;
        }
        if (now - p.tick < kAskAfterMs) continue;
        int charId = 0, team = -1;
        int r = ReadTeam(p.key, p.wkey, &charId, &team);
        if (r == 0) continue;                                    // ask again on the next run
        if (r == -2) QueueLog("CTF team: key %lu skipped: a game call faulted (nothing changed)", p.key);
        p.key = 0;
        if (r != 1) continue;
        QueueTeam(charId, team, 0);
    }
}

typedef int  (__thiscall* BaEnterArenaFn)(void* mgr, DWORD key, DWORD* wk, DWORD team);
typedef void (__thiscall* BaAddMemberFn)(void* arena, DWORD key, DWORD team);
typedef void (__thiscall* PostEventFn)(void* evm, void* obj, DWORD id, DWORD a, DWORD b, DWORD c);

// the game's own arena entry (called from the ShardManager message): note the key, then go on
static int __fastcall BaEnterArenaHook(void* mgr, void* /*edx*/, DWORD key, DWORD* wk, DWORD team)
{
    g_baOwn[g_baOwnNext] = { key, GetTickCount() | 1 };
    g_baOwnNext = (g_baOwnNext + 1) % 64;
    return ((BaEnterArenaFn)kBaEnterArena)(mgr, key, wk, team);
}

// v5.2: the game's own entry counts for the FIRST arena Enter after it only (then it is used up).
// v5.1 kept it for 30 s, so a relog 27 s after the match started was taken for the game's own entry.
static bool BaCameThroughOwnEntry(DWORD key, DWORD now)
{
    for (OwnEntry& e : g_baOwn)
        if (e.tick && e.key == key && now - e.tick < 30000) { e.tick = 0; return true; }
    return false;
}

static void BaRemember(DWORD key, DWORD wkey, BYTE team, DWORD now, void* obj)
{
    BaSeen* slot = nullptr;
    for (BaSeen& b : g_baSeen) {
        if (b.key == key) { slot = &b; break; }
        if (!slot && (!b.key || now - b.tick > 3600000)) slot = &b;
    }
    if (!slot) slot = &g_baSeen[now % 128];
    *slot = { key, wkey, team, now, obj };
}

// this key's earlier entry into this arena in the last 30 minutes (nullptr = none)
static const BaSeen* BaRemembered(DWORD key, DWORD wkey, DWORD now)
{
    for (const BaSeen& b : g_baSeen)
        if (b.key == key && b.wkey == wkey && now - b.tick < 1800000) return &b;
    return nullptr;
}

// Battle Arena: read at Enter itself (the team is set when the player registers, long before the arena;
// both calls are plain map lookups). A respawn enters again, so a miss is read again then.
// before: the player's world key before the game's Enter (same = a move inside the arena, e.g. respawn)
static void NoteBaEnter(void* player, DWORD before)
{
    if (!g_baOn || !player) return;
    int cid = 0, team = -1, r = 0, joined = 0, dbg = 0, own = 0, relog = 0, fresh = 0;
    DWORD jkey = 0, dwk = 0, dbefore = before;
    BYTE dt = 0xFF, dseen = 0xFF;
    __try {
        if (*(DWORD*)player != kPlayerVtable) return;          // monsters / NPCs: never ask them
        DWORD key = ((KeyFn)VFn(player, kVtKey))(player);
        void* mgr = *(void**)kBaMgrPtr;
        DWORD wkey = SafeWorldKey(player);
        if (!key || !mgr || !wkey) return;
        void* arena = ((MatchOfFn)kBaArenaOf)(mgr, wkey);
        if (!arena) return;
        DWORD now = GetTickCount();
        BYTE t = ((TeamOfFn)kBaTeamOf)(arena, key);
        const BaSeen* seen = BaRemembered(key, wkey, now);
        // v5.1: a relog makes a NEW character object; a respawn / move inside the arena keeps the same one.
        // (v5 only looked at the world key, which on a relog is already the arena before Enter: missed.)
        relog = seen && seen->obj != player;
        fresh = before != wkey || relog;                        // came in from outside / logged back in
        own = BaCameThroughOwnEntry(key, now);
        dbg = 1; jkey = key; dwk = wkey; dt = t; dseen = seen ? seen->team : 0xFF;
        if (fresh && g_baJoin && !own) {
            // came back by the rejoin teleport: do what the game's own entry does after its teleport
            BYTE was = t <= 1 ? t : (seen ? seen->team : 0xFF);
            if (was <= 1) {
                if (t > 1) ((BaAddMemberFn)kBaAddMember)(arena, key, was);
                void* evm = *(void**)kEventMgrPtr;
                if (evm)
                    ((PostEventFn)kPostEvent)(evm, player, 0xEF, 3, ((wkey & 0xFFFF) << 16) | was, 0);
                t = was; joined = evm ? 1 : 2; jkey = key;
            }
        }
        if (t <= 1) {
            BaRemember(key, wkey, t, now, player);
            dt = t;
            BYTE* inst = *(BYTE**)((BYTE*)player + kOffInstance);
            int c = inst ? *(int*)(inst + kOffCharId) : 0;
            if (c > 0) { cid = c; team = t; r = 1; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    if (dbg && own)
        QueueLog("Arena enter: key %lu world %08lX through the game's own entry, arena team %s",
                 jkey, dwk, dt == 0 ? "A" : dt == 1 ? "B" : "none");
    if (dbg && !own && fresh && !joined)
        QueueLog("Arena enter: key %lu world %08lX (before %08lX)%s, arena team %s, earlier team %s - not put back (no team known)",
                 jkey, dwk, dbefore, relog ? ", new character object" : "",
                 dt == 0 ? "A" : dt == 1 ? "B" : "none", dseen == 0 ? "A" : dseen == 1 ? "B" : "none");
    if (dbg && !own && !fresh && dt > 1)
        QueueLog("Arena enter: key %lu world %08lX, same character as before, no team (earlier team %s) - left as is",
                 jkey, dwk, dseen == 0 ? "A" : dseen == 1 ? "B" : "none");
    if (joined == 1) QueueLog("Arena rejoin: key %lu back in the match as team %c%s (team list + arena event, like the game's own entry)",
                              jkey, dt == 0 ? 'A' : 'B', relog ? ", relog seen by new character object" : "");
    if (joined == 2) QueueLog("Arena rejoin: key %lu put back on team %c, but no event manager for the arena event", jkey, dt == 0 ? 'A' : 'B');
    if (r == -1) { QueueLog("Arena team: a game call faulted (nothing changed)"); return; }
    if (r == 1) QueueTeam(cid, team, 1);
}

// ---- worker thread: write the queued teams
struct Written { int charId; int team; DWORD tick; };
static Written g_written[2][256];   // worker thread only: skip a write that changes nothing (2 min)

static bool SqlSetTeam(int charId, int team, int kind)
{
    if (!SqlOpen()) return false;
    SQLHSTMT st = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_dbc, &st))) { SqlClose(); g_lastFail = GetTickCount(); return false; }
    SQLSetStmtAttr(st, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)2, 0);
    SQLINTEGER cid = charId, tm = team; SQLLEN l1 = 0, l2 = 0;
    SQLBindParameter(st, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &cid, 0, &l1);
    SQLBindParameter(st, 2, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &tm, 0, &l2);
    SQLRETURN r = SQLExecDirectA(st, (SQLCHAR*)(kind ? "{CALL SILKROAD_R_EVENTS.dbo._x_BaTeam_Set(?, ?)}"
                                                      : "{CALL SILKROAD_R_EVENTS.dbo._x_CtfTeam_Set(?, ?)}"), SQL_NTS);
    bool ok = SQL_SUCCEEDED(r) || r == SQL_NO_DATA;
    if (!ok) {
        SqlError(SQL_HANDLE_STMT, st, kind ? "Arena team write" : "CTF team write");
        SQLFreeHandle(SQL_HANDLE_STMT, st);
        SqlClose(); g_lastFail = GetTickCount();
        return false;
    }
    while (SQLMoreResults(st) == SQL_SUCCESS) {}
    SQLFreeHandle(SQL_HANDLE_STMT, st);
    return true;
}

static bool SqlClearTeams(int kind)
{
    if (!SqlOpen()) return false;
    SQLHSTMT st = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_dbc, &st))) { SqlClose(); g_lastFail = GetTickCount(); return false; }
    SQLSetStmtAttr(st, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);
    SQLRETURN r = SQLExecDirectA(st, (SQLCHAR*)(kind ? "{CALL SILKROAD_R_EVENTS.dbo._x_BaTeam_Clear}"
                                                      : "{CALL SILKROAD_R_EVENTS.dbo._x_CtfTeam_Clear}"), SQL_NTS);
    bool ok = SQL_SUCCEEDED(r) || r == SQL_NO_DATA;
    if (!ok) {
        SqlError(SQL_HANDLE_STMT, st, kind ? "Arena team clear" : "CTF team clear");
        SQLFreeHandle(SQL_HANDLE_STMT, st);
        SqlClose(); g_lastFail = GetTickCount();
        return false;
    }
    while (SQLMoreResults(st) == SQL_SUCCESS) {}
    SQLFreeHandle(SQL_HANDLE_STMT, st);
    return true;
}

static void ArenaFlushTeams()
{
    TeamWrite list[64]; int n;
    EnterCriticalSection(&g_q);
    n = g_tqn; memcpy(list, g_tq, n * sizeof(list[0])); g_tqn = 0;
    LONG clear = InterlockedExchange(&g_clearReq, 0);
    LeaveCriticalSection(&g_q);
    if (clear & 2) {
        memset(g_written[1], 0, sizeof(g_written[1]));
        if (SqlClearTeams(1)) Log("Arena team: Battle Arena ended - _x_BaTeam emptied");
        else Log("Arena team: Battle Arena ended, but emptying _x_BaTeam failed (SQL); old rows are ignored after 2 hours");
    }
    DWORD now = GetTickCount();
    for (int i = 0; i < n; ++i) {
        const TeamWrite& t = list[i];
        Written& w = g_written[t.kind ? 1 : 0][(unsigned)t.charId & 255];
        if (w.charId == t.charId && w.team == t.team && w.tick && now - w.tick < 120000) continue;
        if (SqlSetTeam(t.charId, t.team, t.kind)) {
            w = { t.charId, t.team, now | 1 };
            if (t.kind) Log("Arena team: CharID %d is team %c - written to _x_BaTeam", t.charId, t.team == 0 ? 'A' : 'B');
            else Log("CTF team: CharID %d is team %d (%s) - written to _x_CtfTeam", t.charId, t.team,
                     t.team == 0 ? "red" : "blue");
        } else {
            Log("%s team: CharID %d team %d NOT written (SQL failed; read again on the next respawn)",
                t.kind ? "Arena" : "CTF", t.charId, t.team);
        }
    }
}

// ---- the swapped vtable entries (thiscall: ECX = world; __fastcall gets it in ECX, EDX unused)
static int __fastcall FlagEnterHook(void* world, void* /*edx*/, DWORD a1, void* player)
{
    int r = ((EnterFn)kFlagEnter)(world, a1, player);
    NoteEnter(player);
    return r;
}

static int __fastcall BaEnterHook(void* world, void* /*edx*/, DWORD a1, void* player)
{
    DWORD before = 0;
    __try { if (player && *(DWORD*)player == kPlayerVtable) before = SafeWorldKey(player); }
    __except (EXCEPTION_EXECUTE_HANDLER) { before = 0; }
    int r = ((EnterFn)kBaEnter)(world, a1, player);
    NoteBaEnter(player, before);
    return r;
}

static int __fastcall CtfTimerHook(void* obj, void* /*edx*/, DWORD event)
{
    int r = ((TimerFn)kFlagUpdate)(obj, event);
    RunPending();
    return r;
}

typedef int (__thiscall* EndFn)(void* obj, DWORD arg);
// v5.4: no CTF End hook any more. Vanguard's GameServer.dll loads after us and puts its own handler
// (0x10056A00) in that vtable entry (0x00DF4034); it calls the game's End 0x7DD6F0 directly, so ours never ran.
// _x_CtfTeam is emptied by the SQL side (_GameServerOnFlagWorldFinish), and old rows are ignored after 2 hours.

static int __fastcall BaEndHook(void* obj, void* /*edx*/, DWORD arg)
{
    int r = ((EndFn)kBaEnd)(obj, arg);
    if (g_baOn) {
        EnterCriticalSection(&g_q);
        int k = 0;                                // arena writes still waiting belong to the arena that just ended
        for (int i = 0; i < g_tqn; ++i) if (!g_tq[i].kind) g_tq[k++] = g_tq[i];
        g_tqn = k;
        g_clearReq |= 2;
        LeaveCriticalSection(&g_q);
        QueueLog("Arena team: a Battle Arena schedule ended (End 0x7DB9F0)");
    }
    return r;
}

static bool SwapVtable(DWORD slotAddr, DWORD expect, void* fn)
{
    if (*(DWORD*)slotAddr != expect) {
        Log("CTF team NOT installed: vtable entry 0x%08X is 0x%08X, not 0x%08X (another exe or another hook)",
            slotAddr, *(DWORD*)slotAddr, expect);
        return false;
    }
    DWORD old;
    if (!VirtualProtect((void*)slotAddr, 4, PAGE_READWRITE, &old)) return false;
    *(DWORD*)slotAddr = (DWORD)fn;
    VirtualProtect((void*)slotAddr, 4, old, &old);
    return true;
}

static void ArenaLoadSettings(const char* ini, bool first)
{
    LONG v = (LONG)GetPrivateProfileIntA("rejoin", "ctf", first ? 1 : g_ctfFix, ini) != 0;
    if (first || v != g_ctfFix) Log("CTF team: %s", v ? "on" : "off ([rejoin] ctf=0)");
    InterlockedExchange(&g_ctfFix, v);
    LONG j = (LONG)GetPrivateProfileIntA("rejoin", "ba_join", first ? 1 : g_baJoin, ini) != 0;
    if (first || j != g_baJoin) Log("Arena rejoin (back into the match): %s", j ? "on" : "off ([rejoin] ba_join=0)");
    InterlockedExchange(&g_baJoin, j);
    LONG b = (LONG)GetPrivateProfileIntA("rejoin", "ba", first ? 1 : g_baOn, ini) != 0;
    if (first || b != g_baOn) Log("Arena team: %s", b ? "on" : "off ([rejoin] ba=0)");
    InterlockedExchange(&g_baOn, b);
}

static void InstallBaTeams()
{
    DWORD slotEnter = kBaVtable + kSlotEnter;
    if (*(DWORD*)slotEnter != kBaEnter) {
        Log("Arena team NOT installed: Enter entry 0x%08X is 0x%08X, not 0x%08X", slotEnter, *(DWORD*)slotEnter, kBaEnter);
        return;
    }
    for (DWORD s : kBaEndSlots)
        if (*(DWORD*)s != kBaEnd) {
            Log("Arena team NOT installed: End entry 0x%08X is 0x%08X, not 0x%08X", s, *(DWORD*)s, kBaEnd);
            return;
        }
    // the one call to the game's own arena entry: E8 rel32 -> 0x7C8750
    BYTE* call = (BYTE*)kBaEnterCall;
    if (call[0] != 0xE8 || (DWORD)(kBaEnterCall + 5 + *(int*)(call + 1)) != kBaEnterArena) {
        Log("Arena team NOT installed: 0x%08X is not the call to 0x%08X", kBaEnterCall, kBaEnterArena);
        return;
    }
    if (!SwapVtable(slotEnter, kBaEnter, (void*)&BaEnterHook)) return;
    DWORD old;
    if (VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) {
        *(int*)(call + 1) = (int)((DWORD)&BaEnterArenaHook - (kBaEnterCall + 5));
        VirtualProtect(call, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), call, 5);
    } else {
        InterlockedExchange(&g_baJoin, 0);
        Log("Arena rejoin: the game's arena entry not hooked (VirtualProtect) - back-into-the-match is off");
    }
    int ends = 0;
    for (DWORD s : kBaEndSlots) if (SwapVtable(s, kBaEnd, (void*)&BaEndHook)) ++ends;
    Log("Arena team installed (v5.4: teams + back into the match on rejoin): CGameWorld_BattleArena Enter (0x%08X), "
        "Battle Arena end (%d of 7 schedule entries)", slotEnter, ends);
}

static void InstallArenaRejoin()
{
    InstallBaTeams();
    DWORD slotEnter = kFlagVtable + kSlotEnter, slotUpdate = kTimerSlot;
    if (*(DWORD*)slotEnter != kFlagEnter || *(DWORD*)slotUpdate != kFlagUpdate) {
        Log("CTF team NOT installed: Enter / CTF timer entries are 0x%08X / 0x%08X, not 0x%08X / 0x%08X",
            *(DWORD*)slotEnter, *(DWORD*)slotUpdate, kFlagEnter, kFlagUpdate);
        return;
    }
    if (!SwapVtable(slotUpdate, kFlagUpdate, (void*)&CtfTimerHook)) return;
    if (!SwapVtable(slotEnter, kFlagEnter, (void*)&FlagEnterHook)) {
        SwapVtable(slotUpdate, (DWORD)&CtfTimerHook, (void*)kFlagUpdate);   // undo
        return;
    }
    Log("CTF team installed (v5.4, reads teams only, no teleport): CGameWorld_Flag Enter (0x%08X), CTF timer (0x%08X); "
        "CTF end left to Vanguard + SQL", slotEnter, slotUpdate);
}
