// Unique notice filter: hide the "unique appeared" / "unique killed" notice for the uniques listed in
// SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice. Included by GsSilk.cpp.
//
// How the notice works in SR_GameServer:
//   - spawn (0x730170) / death (0x58C490) of a monster with rarity 3 sends message 0x7808 to the ShardManager:
//     WORD 0x300C, WORD 0x0C05 (appeared) or 0x0C06 (killed), DWORD RefObjID, ...
//   - every GameServer gets it back and the handler 0x4AC2F0 builds packet 0x300C for all its players.
//     Its only call is at 0x4ADC80 (E8 rel32): thiscall(server, msg), return value not used.
// The DLL puts its own function into that call: it peeks the message type + RefObjID and, for a listed unique,
// skips the handler (nobody on this GameServer gets that notice). Everything else goes on unchanged.

static const DWORD kNoticeCall    = 0x004ADC80;
static const DWORD kNoticeHandler = 0x004AC2F0;
static const DWORD kMsgBuf  = 0x1034;   // BYTE* data
static const DWORD kMsgPos  = 0x103C;   // WORD read position
static const DWORD kMsgEnd  = 0x103E;   // WORD data size
static volatile LONG g_unqOn = 1;       // [unique] hide_notice=

struct UnqHide { DWORD refId; BYTE spawn, kill; };
static UnqHide g_unq[512];
static volatile LONG g_unqN = 0;
static CRITICAL_SECTION g_unqCs;

typedef int (__thiscall* NoticeFn)(void* self, void* msg);

// v2: the handler still runs (its GS log lines "Unique Monster Entered! / Killed!" stay); only its last step,
// the send to all players (0x72F880 thiscall(mgr, packet) ret 4, called at 0x4AC4E7), is left out. That send
// gives the packet back to the pool at its end (pool = *(0x10F70C8), vf+0x50(pool, packet)): the DLL does
// the same, so nothing leaks.
static const DWORD kNoticeSendCall = 0x004AC4E7;
static const DWORD kSendToAll      = 0x0072F880;
static const DWORD kPacketPool     = 0x010F70C8;
static bool g_unqMute = false;   // game thread only: set around the handler for a listed unique
static bool g_unqSendHooked = false;

typedef void (__thiscall* SendAllFn)(void* mgr, void* packet);
typedef void (__stdcall*  PoolFreeFn)(void* pool, void* packet);   // pool->vf+0x50, pool pushed as an argument

static void __fastcall NoticeSendHook(void* mgr, void* /*edx*/, void* packet)
{
    if (!g_unqMute) { ((SendAllFn)kSendToAll)(mgr, packet); return; }
    __try {
        BYTE* pkt = (BYTE*)packet;
        *(WORD*)(pkt + kMsgPos) = *(WORD*)(pkt + kMsgEnd);         // as 0x72F880 does before it gives it back
        void* pool = *(void**)kPacketPool;
        ((PoolFreeFn)(*(void***)pool)[0x50 / 4])(pool, packet);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}

static int __fastcall NoticeHook(void* self, void* /*edx*/, void* msg)
{
    if (g_unqOn && g_unqN && msg) {
        WORD type = 0; DWORD ref = 0; bool ok = false;
        __try {
            BYTE* m = (BYTE*)msg;
            BYTE* buf = *(BYTE**)(m + kMsgBuf);
            WORD pos = *(WORD*)(m + kMsgPos), end = *(WORD*)(m + kMsgEnd);
            if (buf && pos + 6 <= end) { type = *(WORD*)(buf + pos); ref = *(DWORD*)(buf + pos + 2); ok = true; }
        } __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; }
        if (ok && (type == 0x0C05 || type == 0x0C06)) {
            bool hide = false;
            EnterCriticalSection(&g_unqCs);
            for (LONG i = 0; i < g_unqN; ++i)
                if (g_unq[i].refId == ref) { hide = type == 0x0C05 ? g_unq[i].spawn != 0 : g_unq[i].kill != 0; break; }
            LeaveCriticalSection(&g_unqCs);
            if (hide && g_unqSendHooked) {
                QueueLog("Unique notice hidden: RefObjID %lu (%s)", ref, type == 0x0C05 ? "appeared" : "killed");
                g_unqMute = true;
                int r = 0;
                __try { r = ((NoticeFn)kNoticeHandler)(self, msg); } __finally { g_unqMute = false; }
                return r;
            }
        }
    }
    return ((NoticeFn)kNoticeHandler)(self, msg);
}

// ---- worker thread: read the list (every minute, and at start)
static DWORD g_unqLast = 0;
static bool  g_unqLoaded = false;

static void UniqueReload()
{
    if (!g_unqOn) return;
    DWORD now = GetTickCount();
    if (g_unqLoaded && now - g_unqLast < 60000) return;
    if (!g_unqLoaded && g_unqLast && now - g_unqLast < 30000) return;   // failed: try again in 30 s
    g_unqLast = now;
    if (!SqlOpen()) return;
    SQLHSTMT st = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_dbc, &st))) { SqlClose(); g_lastFail = GetTickCount(); return; }
    SQLSetStmtAttr(st, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)5, 0);
    SQLRETURN r = SQLExecDirectA(st, (SQLCHAR*)"{CALL SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice_List}", SQL_NTS);
    if (!SQL_SUCCEEDED(r) && r != SQL_NO_DATA) {
        SqlError(SQL_HANDLE_STMT, st, "Unique notice list");
        SQLFreeHandle(SQL_HANDLE_STMT, st);
        SqlClose(); g_lastFail = GetTickCount();
        return;
    }
    static UnqHide list[512];
    LONG n = 0;
    SQLINTEGER id = 0, sp = 0, kl = 0; SQLLEN l1 = 0, l2 = 0, l3 = 0;
    SQLBindCol(st, 1, SQL_C_SLONG, &id, 0, &l1);
    SQLBindCol(st, 2, SQL_C_SLONG, &sp, 0, &l2);
    SQLBindCol(st, 3, SQL_C_SLONG, &kl, 0, &l3);
    while (SQL_SUCCEEDED(SQLFetch(st)))
        if (n < 512 && l1 != SQL_NULL_DATA && id > 0)
            list[n++] = { (DWORD)id, (BYTE)(l2 != SQL_NULL_DATA && sp), (BYTE)(l3 != SQL_NULL_DATA && kl) };
    while (SQLMoreResults(st) == SQL_SUCCESS) {}
    SQLFreeHandle(SQL_HANDLE_STMT, st);
    EnterCriticalSection(&g_unqCs);
    LONG before = g_unqN;
    bool same = before == n && memcmp(g_unq, list, n * sizeof(list[0])) == 0;
    memcpy(g_unq, list, n * sizeof(list[0]));
    g_unqN = n;
    LeaveCriticalSection(&g_unqCs);
    if (!g_unqLoaded || !same) Log("Unique notice: %ld unique(s) with a hidden notice (from _x_UniqueNoNotice)", n);
    g_unqLoaded = true;
}

static void UniqueLoadSettings(const char* ini, bool first)
{
    LONG v = (LONG)GetPrivateProfileIntA("unique", "hide_notice", first ? 1 : g_unqOn, ini) != 0;
    if (first || v != g_unqOn) Log("Unique notice filter: %s", v ? "on" : "off ([unique] hide_notice=0)");
    if (v && !g_unqOn) g_unqLoaded = false;   // read the list again right away
    InterlockedExchange(&g_unqOn, v);
}

static void InstallUniqueNotice()
{
    BYTE* call = (BYTE*)kNoticeCall;
    if (call[0] != 0xE8 || (DWORD)(kNoticeCall + 5 + *(int*)(call + 1)) != kNoticeHandler) {
        Log("Unique notice filter NOT installed: 0x%08X is not the call to 0x%08X", kNoticeCall, kNoticeHandler);
        return;
    }
    BYTE* send = (BYTE*)kNoticeSendCall;
    if (send[0] != 0xE8 || (DWORD)(kNoticeSendCall + 5 + *(int*)(send + 1)) != kSendToAll) {
        Log("Unique notice filter NOT installed: 0x%08X is not the call to 0x%08X", kNoticeSendCall, kSendToAll);
        return;
    }
    DWORD old;
    if (!VirtualProtect(send, 5, PAGE_EXECUTE_READWRITE, &old)) { Log("Unique notice filter NOT installed (VirtualProtect)"); return; }
    *(int*)(send + 1) = (int)((DWORD)&NoticeSendHook - (kNoticeSendCall + 5));
    VirtualProtect(send, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), send, 5);
    g_unqSendHooked = true;
    if (!VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) { Log("Unique notice filter NOT installed (VirtualProtect)"); return; }
    *(int*)(call + 1) = (int)((DWORD)&NoticeHook - (kNoticeCall + 5));
    VirtualProtect(call, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), call, 5);
    Log("Unique notice filter installed (v2, GS log lines kept): calls 0x%08X + 0x%08X -> list from SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice",
        kNoticeCall, kNoticeSendCall);
}
