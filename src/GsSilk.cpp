// GsSilk: dbghelp.dll proxy for SR_GameServer.exe (32-bit).
//
// NPC items with PaymentDevice 4 are paid from SILKROAD_R_ACCOUNT.dbo.SK_Silk.silk_gift.
// The GameServer checks the price against its own in-memory gift silk (player +0x24BC), which is never
// loaded from SK_Silk. This DLL hooks the price check (0x75C360) and, just before it runs, writes the
// player's silk_gift from SK_Silk into that field. Nothing else is changed: no packet, no queue row,
// no call to the silk setter (0x5B89C0, which Vanguard hooks). The real charge is still
// _UsingSilkByUser, which checks SK_Silk itself.
//
// v2/v3 (v3: hook moved to 0x75C384, after the device bits are filled in):
// - Only items whose payment device has bit 4 (gift silk) are touched; gold items etc. cost nothing.
// - SQL runs on a worker thread. The game thread waits at most kWaitMs for the answer, and not at all
//   while SQL is known to be down, so a slow or dead SQL server can never freeze the GameServer.
// - dbghelp.ini is re-read live (checked every kReloadMs) and has an on/off switch: [silk] enabled=.
// - Log lines from the game thread are queued and written by the worker (no file I/O on the game thread).
//
// Every dbghelp export is forwarded to C:\Windows\SysWOW64\dbghelp.dll (forwards.h).
// Settings: dbghelp.ini next to this DLL (v5.8+; an old GS_silk.ini is used only when there is no dbghelp.ini).
// Log: GS_silk.log next to this DLL.

#define WIN32_LEAN_AND_MEAN
#define _CRT_RAND_S             // rand_s (FlagDevilBlues.cpp random blue values)
#include <stdlib.h>
#include <windows.h>
#include <sql.h>
#include <sqlext.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

#include "forwards.h"

#pragma comment(lib, "odbc32.lib")

// ---- SR_GameServer.exe addresses (same exe in GS1..GS8, image base 0x480000) ----
static const DWORD kPriceCheck      = 0x0075C360;  // stdcall(player, a2, a3, info), ret 0x10
static const BYTE  kPriceCheckHead[8] = { 0x8B, 0x44, 0x24, 0x0C, 0x0F, 0xB7, 0x50, 0x06 };
// The caller zeroes info before the call (0x75D0A9); the price check fills it with call 0x75C200.
// So the hook sits right after that call, where EDI = player and ESI = info (payment-device bits at +0):
//   0x75C384  0F B7 C0      movzx eax,ax
//   0x75C387  66 3D 01 00   cmp ax,1
//   0x75C38B  74 0E         jz ...        (left alone)
static const DWORD kHookAt          = 0x0075C384;
static const BYTE  kHookHead[9]     = { 0x0F, 0xB7, 0xC0, 0x66, 0x3D, 0x01, 0x00, 0x74, 0x0E };
static const DWORD kHookLen         = 7;           // movzx + cmp move to the trampoline

// v4: the client's Item Mall shows the gift silk. When the Item Mall opens (or changes tab) the client
// sends 0x7121; the GameServer's handler 0x614DE0 (thiscall, ECX = player, arg = message) answers with
// 0xB121. Hooked at its entry, we also send our own packet 0x35F7 { u32 SK_Silk.silk_gift } to that
// player, built the way the GameServer and Vanguard's GameServer.dll build theirs:
//   msg = player->vt[0x288](opcode); Write(msg, &v, 4) at 0x483390; player->vt[0x28C](msg).
// 0x35F7 is not used by the client, the GameServer or Vanguard. A client without our DLL ignores it
// (CPSMission's handler map has no entry -> returns 0); ours reads it and shows a "Gift Silk" row.
static const DWORD kMallReq         = 0x00614DE0;
static const BYTE  kMallReqHead[6]  = { 0x53, 0x56, 0x8B, 0x74, 0x24, 0x0C };   // push ebx / push esi / mov esi,[esp+0C]
static const DWORD kMallReqLen      = 6;
static const DWORD kMsgWrite        = 0x00483390;  // thiscall(msg, const void*, int)
static const DWORD kVtNewMsg        = 0x288;       // player vtable: thiscall(player, WORD opcode) -> msg
static const DWORD kVtSendMsg       = 0x28C;       // player vtable: thiscall(player, msg)
static const WORD  kGiftSilkPacket  = 0x35F7;
static const DWORD kPlayerVtable    = 0x00DD5ADC;  // CGObjPC
static const DWORD kOffInstance     = 0x34;        // player -> CInstancePC*
static const DWORD kOffCharId       = 0x20;        // CInstancePC -> CharID
static const DWORD kOffGiftSilk     = 0x24BC;      // player -> gift silk (device 4)
static const DWORD kDeviceGift      = 0x4;         // info+0 = payment-device bits (0x75CB32: test bl,4)

static const DWORD kWaitMs          = 250;         // longest the game thread waits for SQL
static const DWORD kFallbackMs      = 60000;       // use the last SK_Silk answer this long if SQL is slow
static const DWORD kRetryMs         = 10000;       // wait this long after a failed connect
static const DWORD kReloadMs        = 5000;        // check dbghelp.ini for changes this often

static char  g_dir[MAX_PATH];
static char  g_ini[MAX_PATH];
static char  g_conn[1024];                     // worker thread only
static volatile LONG g_enabled = 0;            // [silk] enabled=1 and a conn string
static volatile LONG g_logEach = 0;            // [log] each=1
static volatile LONG g_mall = 1;               // [silk] mall=1: send the gift silk when the Item Mall opens
static volatile LONG g_sqlDown = 0;            // set by the worker while SQL fails
static CRITICAL_SECTION g_lock;                // one price check at a time
static CRITICAL_SECTION g_q;                   // request/answer/log queue
static HANDLE g_reqEvent = nullptr, g_doneEvent = nullptr;
static BYTE*  g_tramp = nullptr;

// ---------------------------------------------------------------- log
static void Log(const char* fmt, ...)   // worker thread / DllMain only
{
    char path[MAX_PATH];
    _snprintf_s(path, _TRUNCATE, "%sGS_silk.log", g_dir);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") != 0 || !f) return;
    SYSTEMTIME t; GetLocalTime(&t);
    fprintf(f, "%04d-%02d-%02d %02d:%02d:%02d.%03d  [pid %lu]  ", t.wYear, t.wMonth, t.wDay,
            t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, GetCurrentProcessId());
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a);
    fputc('\n', f);
    fclose(f);
}

// Game-thread log: formatted into a queue, written by the worker within a second.
static char g_logq[64][200];
static int  g_logn = 0;
static void QueueLog(const char* fmt, ...)
{
    char line[200];
    SYSTEMTIME t; GetLocalTime(&t);
    int n = _snprintf_s(line, _TRUNCATE, "(at %02d:%02d:%02d.%03d) ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    if (n < 0) n = 0;
    va_list a; va_start(a, fmt); _vsnprintf_s(line + n, sizeof(line) - n, _TRUNCATE, fmt, a); va_end(a);
    EnterCriticalSection(&g_q);
    if (g_logn < 64) memcpy(g_logq[g_logn++], line, sizeof(line));
    LeaveCriticalSection(&g_q);
}

static void FlushLogQueue()
{
    char lines[64][200]; int n;
    EnterCriticalSection(&g_q);
    n = g_logn; memcpy(lines, g_logq, n * sizeof(lines[0])); g_logn = 0;
    LeaveCriticalSection(&g_q);
    for (int i = 0; i < n; ++i) Log("%s", lines[i]);   // "(at hh:mm:ss.mmm) ..." = when it happened
}

// ---------------------------------------------------------------- SQL (worker thread only)
static SQLHENV g_env = SQL_NULL_HENV;
static SQLHDBC g_dbc = SQL_NULL_HDBC;
static DWORD   g_lastFail = 0;

static void SqlClose()
{
    if (g_dbc) { SQLDisconnect(g_dbc); SQLFreeHandle(SQL_HANDLE_DBC, g_dbc); g_dbc = SQL_NULL_HDBC; }
}

static void SqlError(SQLSMALLINT type, SQLHANDLE h, const char* what)
{
    SQLCHAR state[6] = {0}, msg[512] = {0}; SQLINTEGER native = 0; SQLSMALLINT len = 0;
    SQLGetDiagRecA(type, h, 1, state, &native, msg, sizeof(msg), &len);
    for (size_t n = strlen((char*)msg); n && (msg[n - 1] == '\r' || msg[n - 1] == '\n'); --n) msg[n - 1] = 0;
    Log("SQL %s failed: [%s] %s", what, state, msg);
}

static bool SqlOpen()
{
    if (g_dbc) return true;
    if (!g_conn[0]) return false;
    if (g_lastFail && GetTickCount() - g_lastFail < kRetryMs) return false;
    if (!g_env) {
        if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_ENV, SQL_NULL_HANDLE, &g_env))) { g_env = SQL_NULL_HENV; return false; }
        SQLSetEnvAttr(g_env, SQL_ATTR_ODBC_VERSION, (SQLPOINTER)SQL_OV_ODBC3, 0);
    }
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_DBC, g_env, &g_dbc))) { g_dbc = SQL_NULL_HDBC; g_lastFail = GetTickCount(); return false; }
    SQLSetConnectAttr(g_dbc, SQL_ATTR_LOGIN_TIMEOUT, (SQLPOINTER)2, 0);
    SQLSetConnectAttr(g_dbc, SQL_ATTR_CONNECTION_TIMEOUT, (SQLPOINTER)2, 0);
    SQLRETURN r = SQLDriverConnectA(g_dbc, nullptr, (SQLCHAR*)g_conn, SQL_NTS, nullptr, 0, nullptr, SQL_DRIVER_NOPROMPT);
    if (!SQL_SUCCEEDED(r)) {
        SqlError(SQL_HANDLE_DBC, g_dbc, "connect");
        SQLFreeHandle(SQL_HANDLE_DBC, g_dbc); g_dbc = SQL_NULL_HDBC;
        g_lastFail = GetTickCount();
        return false;
    }
    g_lastFail = 0;
    Log("SQL connected");
    return true;
}

// silk_gift for a character (0 when there is no SK_Silk row), or -1 when SQL failed.
static int SqlReadGift(int charId)
{
    if (!SqlOpen()) return -1;
    SQLHSTMT st = SQL_NULL_HSTMT;
    if (!SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, g_dbc, &st))) { SqlClose(); g_lastFail = GetTickCount(); return -1; }
    SQLSetStmtAttr(st, SQL_ATTR_QUERY_TIMEOUT, (SQLPOINTER)1, 0);
    SQLINTEGER cid = charId; SQLLEN cidLen = 0;
    SQLBindParameter(st, 1, SQL_PARAM_INPUT, SQL_C_SLONG, SQL_INTEGER, 0, 0, &cid, 0, &cidLen);
    int result = -1;
    SQLRETURN r = SQLExecDirectA(st, (SQLCHAR*)
        "SELECT s.silk_gift FROM SILKROAD_R_SHARD.dbo._User u WITH (NOLOCK) "
        "JOIN SILKROAD_R_ACCOUNT.dbo.SK_Silk s WITH (NOLOCK) ON s.JID = u.UserJID "
        "WHERE u.CharID = ?", SQL_NTS);
    if (SQL_SUCCEEDED(r)) {
        if (SQLFetch(st) == SQL_SUCCESS) {
            SQLINTEGER v = 0; SQLLEN ind = 0;
            if (SQL_SUCCEEDED(SQLGetData(st, 1, SQL_C_SLONG, &v, sizeof(v), &ind)) && ind != SQL_NULL_DATA)
                result = v < 0 ? 0 : (int)v;
            else
                result = 0;
        } else {
            result = 0;  // no SK_Silk row: no gift silk
        }
        SQLFreeHandle(SQL_HANDLE_STMT, st);
    } else {
        SqlError(SQL_HANDLE_STMT, st, "query");
        SQLFreeHandle(SQL_HANDLE_STMT, st);
        SqlClose();  // reconnect next time
        g_lastFail = GetTickCount();
    }
    return result;
}

// ---------------------------------------------------------------- settings (live)
static FILETIME g_iniTime;
static bool     g_iniSeen = false;

static void ArenaLoadSettings(const char* ini, bool first);   // ArenaRejoin.cpp ([rejoin] ctf=)
static void ArenaFlushTeams();                                 // ArenaRejoin.cpp (CTF team -> SQL)
static void UniqueLoadSettings(const char* ini, bool first);  // UniqueNotice.cpp ([unique] hide_notice=)
static void UniqueReload();                                    // UniqueNotice.cpp (list from SQL)
static void WheelLoadSettings(const char* ini, bool first);   // Wheel.cpp ([wheel] rates)
static void FdLoadSettings(const char* ini, bool first);      // FlagDevilBlues.cpp ([flag_devil] limits)
static void JobMobLoadSettings(const char* ini, bool first);  // JobMobExp.cpp ([job] monster_exp_*)
static void CtfKeyLoadSettings(const char* ini, bool first);  // CtfKey.cpp ([ctf] key_radius=)

// Reads dbghelp.ini. A missing key keeps the current value, so a half-saved file can't flip anything.
// Returns false (and changes nothing) when the file can't be read.
static bool LoadSettings(bool first)
{
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (!GetFileAttributesExA(g_ini, GetFileExInfoStandard, &fa)) {
        if (first) return false;
        return false;   // file gone or being replaced: keep the current settings
    }
    if (!first && g_iniSeen && CompareFileTime(&fa.ftLastWriteTime, &g_iniTime) == 0) return true;  // unchanged

    char conn[1024];
    GetPrivateProfileStringA("sql", "conn", "", conn, sizeof(conn), g_ini);
    LONG enabled = (LONG)GetPrivateProfileIntA("silk", "enabled", first ? 1 : (g_enabled ? 1 : 0), g_ini) != 0;
    LONG each    = (LONG)GetPrivateProfileIntA("log",  "each",    first ? 0 : g_logEach, g_ini) != 0;
    LONG mall    = (LONG)GetPrivateProfileIntA("silk", "mall",    first ? 1 : g_mall, g_ini) != 0;

    bool connChanged = false;
    if (conn[0] && strcmp(conn, g_conn) != 0) {
        strcpy_s(g_conn, conn);
        connChanged = true;
        SqlClose(); g_lastFail = 0;                // use the new connection on the next read
    }
    if (!g_conn[0]) enabled = 0;                   // nothing to read from
    InterlockedExchange(&g_enabled, enabled);
    InterlockedExchange(&g_logEach, each);
    InterlockedExchange(&g_mall, mall);
    g_iniTime = fa.ftLastWriteTime; g_iniSeen = true;
    ArenaLoadSettings(g_ini, first);
    UniqueLoadSettings(g_ini, first);
    WheelLoadSettings(g_ini, first);
    FdLoadSettings(g_ini, first);
    JobMobLoadSettings(g_ini, first);
    CtfKeyLoadSettings(g_ini, first);

    Log("%s: enabled=%ld mall=%ld each=%ld conn=%s%s", first ? "Settings" : "Settings reloaded", enabled, mall, each,
        g_conn[0] ? (first ? "set" : (connChanged ? "changed" : "unchanged")) : "MISSING",
        (!conn[0] && g_conn[0] && !first) ? " (empty conn= in the file ignored)" : "");
    return true;
}

// ---------------------------------------------------------------- worker thread
// One request slot: the game thread posts (seq, charId); the worker answers (seq, gift).
static LONG g_reqSeq = 0, g_reqCharId = 0;
static LONG g_ansSeq = 0, g_ansGift = -1;
static LONG g_doneSeq = 0;

static DWORD WINAPI Worker(LPVOID)
{
    DWORD lastReload = GetTickCount();
    for (;;) {
        WaitForSingleObject(g_reqEvent, 1000);
        if (GetTickCount() - lastReload >= kReloadMs) { lastReload = GetTickCount(); LoadSettings(false); }
        FlushLogQueue();
        ArenaFlushTeams();
        UniqueReload();

        LONG seq = 0, cid = 0;
        EnterCriticalSection(&g_q);
        if (g_reqSeq != g_doneSeq) { seq = g_reqSeq; cid = g_reqCharId; g_doneSeq = seq; }
        LeaveCriticalSection(&g_q);
        if (!seq) continue;

        int gift = SqlReadGift(cid);
        InterlockedExchange(&g_sqlDown, gift < 0 ? 1 : 0);
        EnterCriticalSection(&g_q);
        g_ansSeq = seq; g_ansGift = gift;
        LeaveCriticalSection(&g_q);
        SetEvent(g_doneEvent);
        if (g_reqSeq != g_doneSeq) SetEvent(g_reqEvent);   // a newer request came in meanwhile
    }
}

// ---------------------------------------------------------------- game thread
struct CacheEntry { int charId; int gift; DWORD tick; };
static CacheEntry g_cache[256];
static LONG g_seqCounter = 0;

// Fresh silk_gift from the worker, else the last answer (< kFallbackMs old), else -1.
static int GiftFor(int charId)
{
    LONG seq = ++g_seqCounter;
    if (seq == 0) seq = ++g_seqCounter;
    EnterCriticalSection(&g_q);
    g_reqSeq = seq; g_reqCharId = charId;
    LeaveCriticalSection(&g_q);
    SetEvent(g_reqEvent);

    int gift = -1;
    if (!g_sqlDown) {
        DWORD start = GetTickCount();
        for (;;) {
            ResetEvent(g_doneEvent);   // reset first, then check: an answer can't slip in between unseen
            EnterCriticalSection(&g_q);
            bool mine = g_ansSeq == seq; int a = g_ansGift;
            LeaveCriticalSection(&g_q);
            if (mine) { gift = a; break; }
            DWORD spent = GetTickCount() - start;
            if (spent >= kWaitMs) break;
            WaitForSingleObject(g_doneEvent, kWaitMs - spent);
        }
    }

    CacheEntry* slot = &g_cache[(unsigned)charId & 255];
    DWORD now = GetTickCount();
    if (gift >= 0) { slot->charId = charId; slot->gift = gift; slot->tick = now; return gift; }
    if (slot->charId == charId && slot->tick && now - slot->tick < kFallbackMs) {
        if (g_logEach) QueueLog("CharID %d: SQL slow or down, using the last SK_Silk value %d", charId, slot->gift);
        return slot->gift;
    }
    return -1;
}

static void FillGift(BYTE* player, DWORD* info)
{
    __try {
        if (!info || !(*info & kDeviceGift)) return;           // not a gift-silk item
        if (!player || *(DWORD*)player != kPlayerVtable) return;
        BYTE* inst = *(BYTE**)(player + kOffInstance);
        if (!inst) return;
        int charId = *(int*)(inst + kOffCharId);
        if (charId <= 0) return;
        int gift = GiftFor(charId);
        if (gift < 0) return;  // no answer: leave the GameServer's own number
        int* field = (int*)(player + kOffGiftSilk);
        if (*field != gift) {
            if (g_logEach) QueueLog("CharID %d: gift silk %d -> %d (SK_Silk)", charId, *field, gift);
            *field = gift;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // a bad pointer means: do nothing
    }
}

static void __cdecl OnPriceCheck(BYTE* player, DWORD* info)
{
    if (!g_enabled) return;
    EnterCriticalSection(&g_lock);
    FillGift(player, info);
    LeaveCriticalSection(&g_lock);
}

// At 0x75C384, after info was filled: EDI = player, ESI = info. The trampoline then runs
// movzx eax,ax / cmp ax,1 and jumps back to the jz at 0x75C38B.
__declspec(naked) static void PriceCheckHook()
{
    __asm {
        pushad
        pushfd
        push esi                    // info
        push edi                    // player
        call OnPriceCheck
        add esp, 8
        popfd
        popad
        jmp dword ptr [g_tramp]
    }
}

// ---------------------------------------------------------------- Item Mall: send the gift silk
static BYTE* g_mallTramp = nullptr;
typedef void* (__thiscall* NewMsgFn)(void* player, DWORD opcode);
typedef void  (__thiscall* MsgWriteFn)(void* msg, const void* data, int size);
typedef void  (__thiscall* SendMsgFn)(void* player, void* msg);

static void SendGift(BYTE* player)
{
    __try {
        if (!player || *(DWORD*)player != kPlayerVtable) return;
        BYTE* inst = *(BYTE**)(player + kOffInstance);
        if (!inst) return;
        int charId = *(int*)(inst + kOffCharId);
        if (charId <= 0) return;
        int gift = GiftFor(charId);
        if (gift < 0) return;                                  // no answer: send nothing (the row stays as it was)
        *(int*)(player + kOffGiftSilk) = gift;                 // same as before a device-4 buy
        DWORD* vt = *(DWORD**)player;
        void* msg = ((NewMsgFn)vt[kVtNewMsg / 4])(player, kGiftSilkPacket);
        if (!msg) return;
        DWORD v = (DWORD)gift;
        ((MsgWriteFn)kMsgWrite)(msg, &v, 4);
        ((SendMsgFn)vt[kVtSendMsg / 4])(player, msg);
        if (g_logEach) QueueLog("CharID %d: Item Mall opened, sent gift silk %d", charId, gift);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        // a bad pointer means: do nothing
    }
}

static void __cdecl OnMallRequest(BYTE* player)
{
    if (!g_enabled || !g_mall) return;
    EnterCriticalSection(&g_lock);
    SendGift(player);
    LeaveCriticalSection(&g_lock);
}

// Entry of 0x614DE0: ECX = player. The trampoline runs push ebx / push esi / mov esi,[esp+0C]
// and jumps back to 0x614DE6.
__declspec(naked) static void MallRequestHook()
{
    __asm {
        pushad
        pushfd
        push ecx                    // player
        call OnMallRequest
        add esp, 4
        popfd
        popad
        jmp dword ptr [g_mallTramp]
    }
}

static bool InstallMallHook()
{
    BYTE* target = (BYTE*)kMallReq;
    __try {
        if (memcmp(target, kMallReqHead, sizeof(kMallReqHead)) != 0) {
            Log("Item Mall gift silk NOT hooked: bytes at 0x%08X are %02X %02X %02X %02X %02X %02X (wrong exe or another hook)",
                kMallReq, target[0], target[1], target[2], target[3], target[4], target[5]);
            return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("Item Mall gift silk NOT hooked: address not readable");
        return false;
    }
    g_mallTramp = (BYTE*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_mallTramp) { Log("Item Mall gift silk NOT hooked: VirtualAlloc failed"); return false; }
    memcpy(g_mallTramp, target, kMallReqLen);
    g_mallTramp[kMallReqLen] = 0xE9;
    *(DWORD*)(g_mallTramp + kMallReqLen + 1) = (DWORD)(target + kMallReqLen) - (DWORD)(g_mallTramp + kMallReqLen + 5);

    DWORD old = 0;
    if (!VirtualProtect(target, kMallReqLen, PAGE_EXECUTE_READWRITE, &old)) { Log("Item Mall gift silk NOT hooked: VirtualProtect failed"); return false; }
    BYTE patch[6] = { 0xE9, 0, 0, 0, 0, 0x90 };              // jmp hook + 1 nop
    *(DWORD*)(patch + 1) = (DWORD)&MallRequestHook - (DWORD)(target + 5);
    memcpy(target, patch, kMallReqLen);
    VirtualProtect(target, kMallReqLen, old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, kMallReqLen);
    Log("Hooked the Item Mall request at 0x%08X (sends gift silk as packet 0x%04X)", kMallReq, kGiftSilkPacket);
    return true;
}

static bool InstallHook()
{
    BYTE* head = (BYTE*)kPriceCheck;
    BYTE* target = (BYTE*)kHookAt;
    __try {
        if (memcmp(head, kPriceCheckHead, sizeof(kPriceCheckHead)) != 0) {
            Log("NOT hooked: bytes at 0x%08X are %02X %02X %02X %02X %02X %02X %02X %02X (wrong exe or another hook)",
                kPriceCheck, head[0], head[1], head[2], head[3], head[4], head[5], head[6], head[7]);
            return false;
        }
        if (memcmp(target, kHookHead, sizeof(kHookHead)) != 0) {
            Log("NOT hooked: bytes at 0x%08X are %02X %02X %02X %02X %02X %02X %02X %02X %02X (wrong exe or another hook)",
                kHookAt, target[0], target[1], target[2], target[3], target[4], target[5], target[6], target[7], target[8]);
            return false;
        }
        if (*(DWORD*)(kPlayerVtable - 4) == 0) {
            Log("NOT hooked: player vtable check failed at 0x%08X", kPlayerVtable);
            return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        Log("NOT hooked: addresses not readable (wrong exe)");
        return false;
    }

    g_tramp = (BYTE*)VirtualAlloc(nullptr, 32, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!g_tramp) { Log("NOT hooked: VirtualAlloc failed"); return false; }
    memcpy(g_tramp, target, kHookLen);                       // movzx eax,ax / cmp ax,1
    g_tramp[kHookLen] = 0xE9;                                // jmp back to the jz at 0x75C38B
    *(DWORD*)(g_tramp + kHookLen + 1) = (DWORD)(target + kHookLen) - (DWORD)(g_tramp + kHookLen + 5);

    DWORD old = 0;
    if (!VirtualProtect(target, kHookLen, PAGE_EXECUTE_READWRITE, &old)) { Log("NOT hooked: VirtualProtect failed"); return false; }
    BYTE patch[7] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90 };        // jmp hook + 2 nops
    *(DWORD*)(patch + 1) = (DWORD)&PriceCheckHook - (DWORD)(target + 5);
    memcpy(target, patch, kHookLen);
    VirtualProtect(target, kHookLen, old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, kHookLen);
    Log("Hooked the price check at 0x%08X (device-4 gift silk from SK_Silk, v4)", kHookAt);
    return true;
}

// The CTF rejoin fix lives in its own file (no change to the silk code above).
#include "ArenaRejoin.cpp"
#include "UniqueNotice.cpp"
#include "UniqueZerk.cpp"
#include "DungeonSight.cpp"
#include "Wheel.cpp"
#include "FlagDevilBlues.cpp"
#include "JobMobExp.cpp"
#include "CtfKey.cpp"

BOOL APIENTRY DllMain(HMODULE h, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(h);
        InitializeCriticalSection(&g_lock);
        InitializeCriticalSection(&g_q);
        InitializeCriticalSection(&g_unqCs);
        GetModuleFileNameA(h, g_dir, MAX_PATH);
        char* slash = strrchr(g_dir, '\\');
        if (slash) slash[1] = 0;
        _snprintf_s(g_ini, _TRUNCATE, "%sdbghelp.ini", g_dir);
        bool oldIni = false;
        if (GetFileAttributesA(g_ini) == INVALID_FILE_ATTRIBUTES) {     // not renamed yet: fall back to the old name
            char old[MAX_PATH];
            _snprintf_s(old, _TRUNCATE, "%sGS_silk.ini", g_dir);
            if (GetFileAttributesA(old) != INVALID_FILE_ATTRIBUTES) { strcpy_s(g_ini, old); oldIni = true; }
        }

        Log("GsSilk v7.6 loaded into %s", GetCommandLineA());
        Log("Settings file: %s%s", g_ini, oldIni ? "  (old name: rename it to dbghelp.ini)" : "");
        if (!LoadSettings(true)) { Log("NOT hooked: no dbghelp.ini next to the DLL"); return TRUE; }
        // The worker exists before the hook goes in. SQL is opened by the worker on the first
        // device-4 price check (never inside DllMain).
        g_reqEvent  = CreateEventA(nullptr, FALSE, FALSE, nullptr);   // auto-reset
        g_doneEvent = CreateEventA(nullptr, TRUE,  FALSE, nullptr);   // manual-reset
        HANDLE t = (g_reqEvent && g_doneEvent) ? CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr) : nullptr;
        if (!t) { InterlockedExchange(&g_enabled, 0); Log("NOT hooked: worker thread failed"); return TRUE; }
        CloseHandle(t);
        if (!InstallHook()) InterlockedExchange(&g_enabled, 0);   // the worker just idles
        else InstallMallHook();                                    // optional: the price check works without it
        InstallArenaRejoin();                                      // CTF rejoin: own team's base (ArenaRejoin.cpp)
        InstallUniqueNotice();                                     // hide listed uniques' notices (UniqueNotice.cpp)
        InstallUniqueZerk();                                       // uniques give no zerk (UniqueZerk.cpp)
        InstallDungeonSight();                                     // open dungeons see the whole arena (DungeonSight.cpp)
        InstallWheel();                                            // Wheel of Fate / Fortune rates (Wheel.cpp)
        InstallFlagDevil();                                        // Flag/Devil blue limits for magic stones (FlagDevilBlues.cpp)
        InstallJobMobExp();                                        // no job EXP from monsters (JobMobExp.cpp)
        InstallCtfKey();                                           // the CTF key only from close by (CtfKey.cpp)
    }
    return TRUE;
}
