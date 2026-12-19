// Wheel of Fate / Wheel of Fortune rates. Included by GsSilk.cpp.
//
// How SR_GameServer.exe rolls a wheel (CEnchant_EnchantNewMagicStone, vtable 0xDD8168, bless 0x5ED810):
//   stone Param3: 1 = Wheel of Fate (rerolls lines + options + values), 2 = Wheel of Fortune (keeps the number of
//   lines, rerolls options + values), 3 = N_O_HOLD (one random existing line).
//   - Lines (Fate only): 0x5ECCF0(tier, rarity). Grade = rarity 0 -> normal, else tier (ItemClass+2)%3 + 2:
//     Star (A) = magic, Moon (B) = rare, Sun (C) = legend. random(1..10000) against _RefRnd_MagicOpt_NumRatio
//     Probability2..; lines = step + 2. Called at 0x5ED914.
//   - Option of each line: 0x5ECDB0(TypeID3/TypeID4 key, std::string* name): random(1..10000) against the
//     _RefRnd_MagicOpt weights of the item part. Called at 0x5ED9D2, once per line.
//   - Value of each line: vf+8 of the option's value object; for list options (vtable 0xE02E54, fn 0x916D40) it is
//     list[rand() % n], the 16-bit values packed in _RefMagicOpt Param2... Called at 0x5EDA2D (Fate/Fortune) and
//     0x5EDB4A (one-line wheel).
//
// This module redirects those four calls to the functions below. With no [wheel] keys set, each one just calls the
// original, so the result is exactly the server's own. Settings (dbghelp.ini, read live like the rest):
//     [wheel]
//     lines_normal=           ; 10 numbers = chance of 2,3,...,11 lines (any total; empty = the DB table)
//     lines_magic=            ;   e.g. lines_legend=300,500,1000,1500,2790,2000,1500,300,100,10
//     lines_rare=
//     lines_legend=
//     options=                ; option rate in percent of its DB weight, e.g. MATTR_STR:300,MATTR_CRITICAL:0
//     values=                 ; value weights by position in the option's value list (lowest first), all options
//     values_str=             ; same for one option, by its FourCC (str, int, dura, hr, er, ...)
//     log=0                   ; 1 = log every roll to GS_silk.log
// v6.1 rule keys:
//     enabled=1               ; 0 = every wheel roll is the server's own (all [wheel] keys ignored)
//     options_weapon= options_armor= options_shield= options_accessory=   ; like options=, for one item part
//                             ;   (a name listed here wins over options=)
//     max_same=0              ; most lines one option may take on an item (0 = no limit = server; 1 = no duplicates)
//     keep_lines=1            ; Fate line count: 1 = server (never below the item's current count), 0 = may drop,
//                             ;   2 = never drops (also when the item flag that normally turns the rule off is set)
//     grade_plain=normal grade_star=magic grade_moon=rare grade_sun=legend   ; which lines_ table each seal uses
// v6.2:
//     success=                ; chance in % that the wheel works (empty = server: stone Param2, i.e. always for
//                             ;   the mall wheels). On a fail the server's own fail path runs (0x5E7926).
//     [wheel:CODENAME]        ; special rates for one item: any [wheel] key, the rest comes from [wheel].
//                             ;   CODENAME = the wheeled item or the wheel stone; NAME_* matches every codename
//                             ;   starting with NAME_. Wheeled item beats stone; exact beats *, longer * beats shorter.
// v6.3 (full control of the result):
//     line_count=             ; Wheel of Fate: exactly this many lines (2..11), the lines_ tables are not used
//     force=                  ; the option of each line in order, e.g. force=MATTR_STR,MATTR_STR,MATTR_INT,*
//                             ;   (* = picked as usual). A forced option is used even if max_same / options= say no.
//                             ;   An option the item part can't have (e.g. MATTR_CRITICAL on armor) is logged and
//                             ;   that line is picked as usual.
//     amount_<OPTION>=        ; the value of that option: a number (used as it is), max / min (highest / lowest
//                             ;   of the server's list for the item's degree), or a-b (a server value between a and
//                             ;   b, even pick). OPTION = codename (amount_MATTR_STR=8) or FourCC (amount_str=8:
//                             ;   also covers MATTR_STR_SET). Codename beats FourCC, both beat values_.
//     The server calls, per line: option pick (0x5ED9D2), lookup by name (0x90CCE0), value (0x5EDA2D), so the value
//     hook knows the line's option. The one-line wheel (0x5EDB4A) has no pick: only FourCC amount_ keys work there.
// v6.4 pity counter, Wheel of Fortune only ([pity] fortune_chest=MATTR_STR:8:30000[:25000]):
//   Wheel kind = stone ref +0x2E0 (Param3: 1 Fate, 2 Fortune, 3 one line), read at 0x5ED8E7 (mov eax,[eax+2E0]).
//   Lines of the item = (item+0x34)->+0x58 - 1 (MagParamNum, FUN_0054ab90: 0x54AB90 mov eax,[ecx+34] / mov al,[eax+58]).
//   Item key = vtable +0x434 of the wheeled item (inv+0x25AE) = ItemDBID (_Items.ID64): the server reads it from the
//   same pointer at 0x5EC76D (mov eax,[edx+434] / mov ecx,esi), sets it from the DB ("Setting Item DBID is 0!",
//   vf+0x430) and checks it against query results ("ItemDBID is different"). All three are checked byte by byte at
//   start; any difference = pity off ("Wheel pity NOT installed").
//   Only Fortune spins on a chest (TypeID4 3 of an armor TypeID3) with fortune_chest_lines lines (11) count.
//   Spin n: n >= guarantee -> hit; n > start -> hit with 1/(guarantee - n + 1) (= even over start+1..guarantee);
//   else no hit. A hit gives exactly N lines of the option (random positions), the other lines the usual pick
//   without that option, then the counter goes to 0. No hit: the option is held to at most N-1 lines, so N or
//   more only ever comes from a hit. Values are not touched. Counters: text file "ID64 count" per line
//   ([pity] file=, default wheel_pity.txt next to dbghelp.ini), read and replaced under a lock file on every
//   counted spin, so a restart or another GameServer using the same file keeps the count.
// Success roll: 0x5E7913 (call rand / cdq / mov ecx,100 / idiv / cmp edx,[esp+14] / jle 0x5E79A5) is replaced by
// push esi / push [esp+18] / call WheelSuccess (stdcall) / test eax,eax / jnz 0x5E79A5 / nop.
// Item: this+8 -> +0x25AE wheeled item, +0x25BA stone; item+0x34 -> +0x18 = ref; ref+0x10 = codename (std::string).
// max_same works by re-picking (with options= rates), at most 200 picks; if an item part has fewer options than
// lines, the last pick is kept. keep_lines patches the jnz at 0x5ED926 (75 18 / EB 18 / 90 90).
// options: the server's pick is kept or re-picked with chance rate / highest rate, so the result is the DB weight
// times the rate (0 = never, while another option is possible). values: the last weight repeats for longer lists.

static const DWORD kWheelCountCall = 0x005ED914;   // call 0x5ECCF0
static const DWORD kWheelPickCall  = 0x005ED9D2;   // call 0x5ECDB0
static const DWORD kWheelValue1    = 0x005EDA2A;   // mov eax,[edx+8] / call eax       (ecx = value object)
static const DWORD kWheelValue2    = 0x005EDB45;   // mov edx,[eax+8] / mov ecx,esi / call edx
static const DWORD kWheelCountFn   = 0x005ECCF0;
static const DWORD kWheelPickFn    = 0x005ECDB0;
static const DWORD kValueListVt    = 0x00E02E54;   // list-of-values object (list at +0x14..+0x18)
static const DWORD kWheelEntry     = 0x005ED810;   // push -1 / push 0x00CCD22B (bless entry: new wheel)
static const DWORD kWheelKeepJnz   = 0x005ED926;   // jnz 0x5ED940 (item flag set: skip the keep-current-count rule)
static const DWORD kWheelRoll      = 0x005E7913;   // success roll, 19 bytes (see above)
static const DWORD kWheelRollOk    = 0x005E79A5;   // success: run the bless (vf+0x28)
static const DWORD kGameRand       = 0x00C72EB7;   // CRT rand() of the exe

struct WheelOpt { char name[48]; int rate; };
struct WheelFcc { char fcc[8]; int n; int w[16]; };
struct WheelOptSet { WheelOpt opt[48]; int n; };
struct WheelAmt { char key[48]; bool isName; int mode, a, b; };   // mode 1 fixed a, 2 max, 3 min, 4 range a..b
static const char* kPartName[5] = { "options", "options_weapon", "options_armor", "options_shield", "options_accessory" };
struct WheelCfg {
    bool enabled;
    int  lines[5][10]; bool hasLines[5];           // [grade 1..4][2..11 lines]
    WheelOptSet set[5]; int maxRate;               // [0] options=, [1..4] per item part
    int  maxSame, keepLines, gradeOf[4];           // gradeOf[plain, star, moon, sun]
    int  vals[16]; int nVals;                      // values=
    WheelFcc fcc[16]; int nFcc;                    // values_<fourcc>=
    bool log;
    int  success;                                  // basis points 0..10000, -1 = server
    int  lineCount;                                // line_count= (0 = off)
    char force[12][48]; int nForce;                // force= ("*" = as usual)
    WheelAmt amt[32]; int nAmt;                    // amount_<OPTION>=
};
struct WheelItemCfg { char name[64]; int len; bool prefix; WheelCfg* cfg; };
struct WheelAll { WheelCfg* base; WheelItemCfg item[128]; int nItem; };
static WheelAll* volatile g_wheel = nullptr;
struct PityCfg { bool on; char opt[48]; int need, guarantee, start, lines; char file[MAX_PATH]; };
static PityCfg* volatile g_pity = nullptr;          // swapped whole on reload (old copies kept)
static bool g_pityBytesOk = false;       // swapped whole on reload (old copies are kept: small, rare)
static WheelCfg* g_wcur = nullptr;                 // config of the wheel being rolled now (game thread)
static char g_wcurName[64] = "";                   // its [wheel:...] section, "" = [wheel]
static const char* kGradeName[5] = { "?", "normal", "magic", "rare", "legend" };

static DWORD g_wrng = 0;
static DWORD WheelRand()                           // xorshift32 (game thread)
{
    if (!g_wrng) { LARGE_INTEGER q; QueryPerformanceCounter(&q); g_wrng = q.LowPart ^ GetTickCount() ^ 0x9E3779B9; if (!g_wrng) g_wrng = 1; }
    g_wrng ^= g_wrng << 13; g_wrng ^= g_wrng >> 17; g_wrng ^= g_wrng << 5;
    return g_wrng;
}
static DWORD WheelRange(DWORD n) { return n ? (DWORD)(((unsigned __int64)WheelRand() * n) >> 32) : 0; }  // 0..n-1

// -- pity counter file: one "ID64 count" per line, replaced whole under <file>.lock (all GameServers may share it)
static bool PityFileBump(const char* file, unsigned __int64 id, int guarantee, int start, int& spin, bool& hit, char* err, size_t errCap)
{
    char lockName[MAX_PATH + 8], tmpName[MAX_PATH + 8];
    _snprintf_s(lockName, _TRUNCATE, "%s.lock", file);
    _snprintf_s(tmpName, _TRUNCATE, "%s.tmp%lu", file, GetCurrentProcessId());
    HANDLE lk = INVALID_HANDLE_VALUE;
    for (int i = 0; i < 100 && lk == INVALID_HANDLE_VALUE; i++) {   // up to ~1 s
        lk = CreateFileA(lockName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (lk == INVALID_HANDLE_VALUE) Sleep(10);
    }
    if (lk == INVALID_HANDLE_VALUE) { _snprintf_s(err, errCap, _TRUNCATE, "lock file busy or not writable (%lu)", GetLastError()); return false; }
    char* data = nullptr; DWORD size = 0;
    HANDLE f = CreateFileA(file, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f != INVALID_HANDLE_VALUE) {
        size = GetFileSize(f, nullptr);
        if (size == INVALID_FILE_SIZE || size > 64 * 1024 * 1024) { CloseHandle(f); CloseHandle(lk); _snprintf_s(err, errCap, _TRUNCATE, "file too big"); return false; }
        data = (char*)malloc(size + 1);
        DWORD got = 0;
        if (!data || !ReadFile(f, data, size, &got, nullptr) || got != size) { CloseHandle(f); CloseHandle(lk); free(data); _snprintf_s(err, errCap, _TRUNCATE, "read failed"); return false; }
        data[size] = 0;
        CloseHandle(f);
    } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
        DWORD e = GetLastError(); CloseHandle(lk); _snprintf_s(err, errCap, _TRUNCATE, "cannot open (%lu)", e); return false;
    }
    size_t cap = size + 64; char* out = (char*)malloc(cap); size_t len = 0;
    if (!out) { free(data); CloseHandle(lk); _snprintf_s(err, errCap, _TRUNCATE, "out of memory"); return false; }
    int old = 0; bool found = false;
    char* ctx = nullptr;
    for (char* ln = data ? strtok_s(data, "\r\n", &ctx) : nullptr; ln; ln = strtok_s(nullptr, "\r\n", &ctx)) {
        unsigned __int64 k = 0; int n = 0;
        if (sscanf_s(ln, "%I64u %d", &k, &n) != 2) continue;          // junk lines dropped
        if (k == id) { if (!found) { old = n; found = true; } continue; }
        len += _snprintf_s(out + len, cap - len, _TRUNCATE, "%I64u %d\r\n", k, n);
    }
    free(data);
    spin = (old < 0 ? 0 : old) + 1;
    hit = spin >= guarantee || (spin > start && WheelRange((DWORD)(guarantee - spin + 1)) == 0);
    len += _snprintf_s(out + len, cap - len, _TRUNCATE, "%I64u %d\r\n", id, hit ? 0 : spin);
    bool ok = false;
    HANDLE w = CreateFileA(tmpName, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (w != INVALID_HANDLE_VALUE) {
        DWORD put = 0;
        ok = WriteFile(w, out, (DWORD)len, &put, nullptr) && put == len && FlushFileBuffers(w);
        CloseHandle(w);
        ok = ok && MoveFileExA(tmpName, file, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok) DeleteFileA(tmpName);
    }
    if (!ok) _snprintf_s(err, errCap, _TRUNCATE, "write failed (%lu)", GetLastError());
    free(out);
    CloseHandle(lk);
    return ok;
}

static bool g_wheelHooked = false;
static int ParseInts(const char* s, int* out, int max)
{
    int n = 0; char buf[512]; strncpy_s(buf, s, _TRUNCATE);
    char* ctx = nullptr;
    for (char* t = strtok_s(buf, ", \t", &ctx); t && n < max; t = strtok_s(nullptr, ", \t", &ctx)) {
        int v = atoi(t); out[n++] = v < 0 ? 0 : v;
    }
    return n;
}

static void WheelSetKeep(int mode)                 // keep_lines -> the jnz at 0x5ED926
{
    static const BYTE b[3][2] = { { 0xEB, 0x18 }, { 0x75, 0x18 }, { 0x90, 0x90 } };
    if (!g_wheelHooked || mode < 0 || mode > 2 || memcmp((void*)kWheelKeepJnz, b[mode], 2) == 0) return;
    DWORD old;
    if (!VirtualProtect((void*)kWheelKeepJnz, 2, PAGE_EXECUTE_READWRITE, &old)) return;
    InterlockedExchange16((SHORT volatile*)kWheelKeepJnz, *(const SHORT*)b[mode]);   // one 2-byte write
    VirtualProtect((void*)kWheelKeepJnz, 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)kWheelKeepJnz, 2);
}
static void WheelApplyKeep()                       // after a reload: the [wheel] value (items set theirs per roll)
{
    WheelAll* a = g_wheel;
    if (a && a->base) WheelSetKeep(a->base->enabled ? a->base->keepLines : 1);
}

#define WHEEL_ABSENT "\x01"
static bool WKey(const char* sec, const char* key, char* buf, DWORD n, const char* ini)
{
    GetPrivateProfileStringA(sec, key, WHEEL_ABSENT, buf, n, ini);
    return strcmp(buf, WHEEL_ABSENT) != 0;
}
#define WADD(...) (len += _snprintf_s(line + len, cap - len, _TRUNCATE, __VA_ARGS__))

// reads the keys present in section sec into c (c already holds the defaults or the [wheel] copy)
static void WheelParse(WheelCfg* c, const char* ini, const char* sec, char* line, size_t cap, int& len)
{
    char buf[1024];
    static const char* keys[5] = { nullptr, "lines_normal", "lines_magic", "lines_rare", "lines_legend" };
    for (int g = 1; g <= 4; g++) {
        if (!WKey(sec, keys[g], buf, sizeof(buf), ini)) continue;
        int v[10] = {}; int n = ParseInts(buf, v, 10), sum = 0;
        for (int i = 0; i < n; i++) sum += v[i];
        c->hasLines[g] = false;
        if (n && sum > 0) {
            memcpy(c->lines[g], v, sizeof(v)); c->hasLines[g] = true;
            WADD(" %s=", kGradeName[g]);
            for (int i = 0; i < 10; i++) WADD("%s%d", i ? "," : "", v[i]);
        } else if (n) Log("Wheel [%s]: %s ignored (all zero)", sec, keys[g]);
    }
    for (int s = 0; s < 5; s++) {
        if (!WKey(sec, kPartName[s], buf, sizeof(buf), ini)) continue;
        WheelOptSet& set = c->set[s];
        set.n = 0;
        char* ctx = nullptr; bool any = false;
        for (char* t = strtok_s(buf, ", \t", &ctx); t && set.n < 48; t = strtok_s(nullptr, ", \t", &ctx)) {
            char* colon = strchr(t, ':');
            if (!colon || colon == t) { Log("Wheel [%s]: %s entry '%s' ignored (use NAME:percent)", sec, kPartName[s], t); continue; }
            *colon = 0;
            WheelOpt& o = set.opt[set.n++];
            strncpy_s(o.name, t, _TRUNCATE); _strupr_s(o.name);
            o.rate = atoi(colon + 1); if (o.rate < 0) o.rate = 0;
            WADD("%s%s:%d%%", any ? "," : " ", o.name, o.rate);
            any = true;
        }
        if (any && s) WADD(" (%s)", kPartName[s] + 8);
    }
    if (WKey(sec, "values", buf, sizeof(buf), ini)) {
        c->nVals = ParseInts(buf, c->vals, 16);
        if (c->nVals) WADD(" values=%s", buf);
    }
    char keysBuf[4096];
    DWORD kn = GetPrivateProfileStringA(sec, nullptr, "", keysBuf, sizeof(keysBuf), ini);
    for (const char* k = keysBuf; kn && *k; k += strlen(k) + 1) {
        if (_strnicmp(k, "values_", 7) != 0 || !k[7] || strlen(k + 7) > 4) continue;
        GetPrivateProfileStringA(sec, k, "", buf, sizeof(buf), ini);
        char f[8]; strncpy_s(f, k + 7, _TRUNCATE); _strlwr_s(f);
        int i = 0;
        for (; i < c->nFcc; i++) if (strcmp(c->fcc[i].fcc, f) == 0) break;
        int w[16]; int n = ParseInts(buf, w, 16);
        if (!n) {                                  // empty: back to the server's pick for this option
            if (i < c->nFcc) { c->fcc[i] = c->fcc[c->nFcc - 1]; c->nFcc--; }
            continue;
        }
        if (i == c->nFcc) { if (c->nFcc >= 16) continue; c->nFcc++; }
        WheelFcc& e = c->fcc[i];
        strcpy_s(e.fcc, f); memcpy(e.w, w, sizeof(w)); e.n = n;
        WADD(" %s=%s", k, buf);
    }
    for (const char* k = keysBuf; kn && *k; k += strlen(k) + 1) {
        if (_strnicmp(k, "amount_", 7) != 0 || !k[7]) continue;
        GetPrivateProfileStringA(sec, k, "", buf, sizeof(buf), ini);
        char key[48]; strncpy_s(key, k + 7, _TRUNCATE);
        bool isName = strlen(key) > 4 || strchr(key, '_') != nullptr;
        if (isName) _strupr_s(key); else _strlwr_s(key);
        int i = 0;
        for (; i < c->nAmt; i++) if (_stricmp(c->amt[i].key, key) == 0) break;
        char v[64]; strncpy_s(v, buf, _TRUNCATE);
        for (char* q = v; *q; q++) if (*q == ' ' || *q == '\t') { memmove(q, q + 1, strlen(q)); q--; }
        WheelAmt e = {}; strcpy_s(e.key, key); e.isName = isName;
        const char* dash = strchr(v + 1, '-');
        if (!v[0]) e.mode = 0;
        else if (_stricmp(v, "max") == 0) e.mode = 2;
        else if (_stricmp(v, "min") == 0) e.mode = 3;
        else if (dash && isdigit((BYTE)v[0]) && isdigit((BYTE)dash[1])) { e.mode = 4; e.a = atoi(v); e.b = atoi(dash + 1); if (e.a > e.b) { int x = e.a; e.a = e.b; e.b = x; } }
        else if (isdigit((BYTE)v[0])) { e.mode = 1; e.a = atoi(v); }
        else { Log("Wheel [%s]: %s=%s ignored (a number, max, min or a-b)", sec, k, buf); continue; }
        if (!e.mode) {                             // empty: back to values_ / the server for this option
            if (i < c->nAmt) { c->amt[i] = c->amt[c->nAmt - 1]; c->nAmt--; }
            continue;
        }
        if (i == c->nAmt) { if (c->nAmt >= 32) { Log("Wheel [%s]: more than 32 amount_ keys, %s ignored", sec, k); continue; } c->nAmt++; }
        c->amt[i] = e;
        WADD(" amount_%s=%s", key, v);
    }
    if (WKey(sec, "line_count", buf, sizeof(buf), ini)) {
        int n = buf[0] ? atoi(buf) : 0;
        if (n && (n < 2 || n > 11)) Log("Wheel [%s]: line_count=%s ignored (2 to 11, empty = off)", sec, buf);
        else { c->lineCount = n; if (n) WADD(" line_count=%d", n); }
    }
    if (WKey(sec, "force", buf, sizeof(buf), ini)) {
        c->nForce = 0;
        char* ctx = nullptr;
        for (char* tk = strtok_s(buf, ", \t", &ctx); tk && c->nForce < 12; tk = strtok_s(nullptr, ", \t", &ctx)) {
            strncpy_s(c->force[c->nForce], tk, _TRUNCATE); _strupr_s(c->force[c->nForce]);
            c->nForce++;
        }
        if (c->nForce) {
            WADD(" force=");
            for (int i = 0; i < c->nForce; i++) WADD("%s%s", i ? "," : "", c->force[i]);
        }
    }
    if (WKey(sec, "log", buf, sizeof(buf), ini)) c->log = atoi(buf) != 0;
    if (WKey(sec, "enabled", buf, sizeof(buf), ini)) c->enabled = !buf[0] || atoi(buf) != 0;
    if (WKey(sec, "max_same", buf, sizeof(buf), ini)) {
        c->maxSame = atoi(buf); if (c->maxSame < 0) c->maxSame = 0;
        if (c->maxSame) WADD(" max_same=%d", c->maxSame);
    }
    if (WKey(sec, "keep_lines", buf, sizeof(buf), ini)) {
        int k = buf[0] ? atoi(buf) : 1;
        if (k < 0 || k > 2) Log("Wheel [%s]: keep_lines=%d ignored (0, 1 or 2)", sec, k);
        else { c->keepLines = k; if (k != 1) WADD(" keep_lines=%d", k); }
    }
    static const char* sealKey[4] = { "grade_plain", "grade_star", "grade_moon", "grade_sun" };
    for (int i = 0; i < 4; i++) {
        if (!WKey(sec, sealKey[i], buf, sizeof(buf), ini)) continue;
        if (!buf[0]) { c->gradeOf[i] = i + 1; continue; }
        int g = 0;
        for (int k = 1; k <= 4; k++) if (_stricmp(buf, kGradeName[k]) == 0) g = k;
        if (!g) { Log("Wheel [%s]: %s=%s ignored (normal, magic, rare or legend)", sec, sealKey[i], buf); continue; }
        c->gradeOf[i] = g;
        if (g != i + 1) WADD(" %s=%s", sealKey[i], kGradeName[g]);
    }
    if (WKey(sec, "success", buf, sizeof(buf), ini)) {
        if (!buf[0]) c->success = -1;
        else {
            double v = atof(buf);
            if (v < 0 || v > 100) Log("Wheel [%s]: success=%s ignored (0 to 100)", sec, buf);
            else { c->success = (int)(v * 100 + 0.5); WADD(" success=%s%%", buf); }
        }
    }
    c->maxRate = 100;
    for (int s = 0; s < 5; s++) for (int i = 0; i < c->set[s].n; i++) if (c->set[s].opt[i].rate > c->maxRate) c->maxRate = c->set[s].opt[i].rate;
}

static void WheelLoadSettings(const char* ini, bool first)
{
    WheelAll* a = (WheelAll*)calloc(1, sizeof(WheelAll));
    WheelCfg* c = (WheelCfg*)calloc(1, sizeof(WheelCfg));
    if (!a || !c) { free(a); free(c); return; }
    c->enabled = true; c->keepLines = 1; c->success = -1;
    for (int i = 0; i < 4; i++) c->gradeOf[i] = i + 1;   // server: plain normal, star magic, moon rare, sun legend
    char line[1600]; int len = 0; line[0] = 0;
    WheelParse(c, ini, "wheel", line, sizeof(line), len);
    a->base = c;
    const char* tag = first ? "Settings" : "Settings reloaded";
    if (!c->enabled) Log("%s: wheel = server's own (enabled=0)", tag);
    else Log("%s: wheel%s%s", tag, len ? line : " = server's own (no [wheel] keys)", c->log ? " log=1" : "");
    // [wheel:CODENAME] sections
    static char names[32768];
    DWORD nn = GetPrivateProfileSectionNamesA(names, sizeof(names), ini);
    for (const char* s = names; nn && *s; s += strlen(s) + 1) {
        if (_strnicmp(s, "wheel:", 6) != 0 || !s[6]) continue;
        if (a->nItem >= 128) { Log("Wheel: more than 128 [wheel:...] sections, [%s] ignored", s); continue; }
        WheelCfg* ic = (WheelCfg*)malloc(sizeof(WheelCfg));
        if (!ic) break;
        memcpy(ic, c, sizeof(WheelCfg));
        len = 0; line[0] = 0;
        WheelParse(ic, ini, s, line, sizeof(line), len);
        WheelItemCfg& it = a->item[a->nItem++];
        strncpy_s(it.name, s + 6, _TRUNCATE); _strupr_s(it.name);
        it.len = (int)strlen(it.name);
        it.prefix = it.len && it.name[it.len - 1] == '*';
        if (it.prefix) it.name[--it.len] = 0;
        it.cfg = ic;
        if (!ic->enabled) Log("%s: [%s] = server's own (enabled=0)", tag, s);
        else Log("%s: [%s]%s", tag, s, len ? line : " (no keys: same as [wheel])");
    }
    // [pity]
    PityCfg* pc = (PityCfg*)calloc(1, sizeof(PityCfg));
    if (pc) {
        char buf[512];
        pc->lines = 11;
        if (WKey("pity", "fortune_chest_lines", buf, sizeof(buf), ini) && buf[0]) {
            int n = atoi(buf);
            if (n >= 1 && n <= 12) pc->lines = n; else Log("Wheel pity: fortune_chest_lines=%s ignored (1 to 12)", buf);
        }
        GetPrivateProfileStringA("pity", "file", "", buf, sizeof(buf), ini);
        if (!buf[0]) strcpy_s(buf, "wheel_pity.txt");
        if (buf[0] == '\\' || (buf[0] && buf[1] == ':')) strncpy_s(pc->file, buf, _TRUNCATE);
        else {
            char dir[MAX_PATH]; strncpy_s(dir, ini, _TRUNCATE);
            char* sl = strrchr(dir, '\\'); if (sl) sl[1] = 0; else dir[0] = 0;
            _snprintf_s(pc->file, _TRUNCATE, "%s%s", dir, buf);
        }
        if (WKey("pity", "fortune_chest", buf, sizeof(buf), ini) && buf[0]) {
            char v[512]; strncpy_s(v, buf, _TRUNCATE);
            char* f[4] = {}; int nf = 0; char* ctx = nullptr;
            for (char* tk = strtok_s(v, ": \t", &ctx); tk && nf < 4; tk = strtok_s(nullptr, ": \t", &ctx)) f[nf++] = tk;
            int need = nf > 1 ? atoi(f[1]) : 0, g = nf > 2 ? atoi(f[2]) : 0;
            int st = nf > 3 ? atoi(f[3]) : g - g / 6;
            if (nf < 3 || need < 1 || need > pc->lines || g < 1 || st < 0 || st >= g)
                Log("Wheel pity: fortune_chest=%s ignored (OPTION:lines:guarantee[:start], lines 1..%d, start below guarantee)", buf, pc->lines);
            else {
                strncpy_s(pc->opt, f[0], _TRUNCATE); _strupr_s(pc->opt);
                pc->need = need; pc->guarantee = g; pc->start = st; pc->on = true;
            }
        }
        if (pc->on && !g_pityBytesOk && g_wheelHooked)
            Log("Wheel pity: OFF (this exe failed the pity byte checks)");
        else if (pc->on)
            Log("Settings%s: pity = Wheel of Fortune on %d-line chests: exactly %d x %s guaranteed at spin %d, chance rising from spin %d; "
                "before that at most %d x %s; counters in %s", first ? "" : " reloaded", pc->lines, pc->need, pc->opt, pc->guarantee,
                pc->start + 1, pc->need - 1, pc->opt, pc->file);
        else Log("Settings%s: pity = off (no [pity] fortune_chest)", first ? "" : " reloaded");
        InterlockedExchangePointer((void* volatile*)&g_pity, pc);
    }
    WheelAll* old = (WheelAll*)InterlockedExchangePointer((void* volatile*)&g_wheel, a);
    (void)old;   // kept: the game thread may still be reading it
    WheelApplyKeep();
}

// -- the four hooks (game thread)

typedef BYTE  (__fastcall* WheelCountFn)(void* mgr, void* edx, int tier, int rarity);
typedef void  (__fastcall* WheelPickFn)(void* mgr, void* edx, DWORD key, void* name);
typedef DWORD (__fastcall* WheelValueFn)(void* obj, void* edx);

static WheelCfg* WheelCur() { WheelAll* a = g_wheel; return g_wcur ? g_wcur : (a ? a->base : nullptr); }

static BYTE __fastcall WheelCount(void* mgr, void* edx, int tier, int rarity)
{
    WheelCfg* c = WheelCur();
    int seal = (BYTE)rarity == 0 ? 0 : tier + 1;   // plain, star (A), moon (B), sun (C)
    int grade = seal >= 0 && seal <= 3 ? seal + 1 : 0;
    if (c && c->enabled && grade) {
        grade = c->gradeOf[seal];
        if (grade == 1) rarity = 0; else { tier = grade - 2; rarity = 1; }   // the server's table for that grade
    }
    if (c && c->enabled && c->lineCount) {
        if (c->log) QueueLog("Wheel of Fate: %s item -> %d lines (line_count)", grade >= 1 && grade <= 4 ? kGradeName[grade] : "?", c->lineCount);
        return (BYTE)c->lineCount;
    }
    if (!c || !c->enabled || grade < 1 || grade > 4 || !c->hasLines[grade]) {
        BYTE n = ((WheelCountFn)kWheelCountFn)(mgr, edx, tier, rarity);
        if (c && c->log) QueueLog("Wheel of Fate: %s item -> %u lines (server table)", grade >= 1 && grade <= 4 ? kGradeName[grade] : "?", n);
        return n;
    }
    const int* p = c->lines[grade]; DWORD sum = 0;
    for (int i = 0; i < 10; i++) sum += p[i];
    DWORD r = WheelRange(sum), acc = 0; BYTE n = 11;
    for (int i = 0; i < 10; i++) { acc += p[i]; if (r < acc) { n = (BYTE)(i + 2); break; } }
    if (c->log) QueueLog("Wheel of Fate: %s item -> %u lines (dbghelp.ini)", kGradeName[grade], n);
    return n;
}

// std::string of this exe: +4 inline buffer or pointer (capacity >= 16), +0x14 size, +0x18 capacity
static const char* WheelStr(void* s)
{
    BYTE* b = (BYTE*)s;
    return *(DWORD*)(b + 0x18) >= 16 ? *(const char**)(b + 4) : (const char*)(b + 4);
}

// options picked on the item being wheeled now (reset at the wheel's entry, game thread)
static struct { char name[48]; int n; } g_wpick[16];
static int g_wpickN = 0;
static int g_wline = 0;                            // lines picked so far on this wheel
static char g_wlast[48] = "";                      // the option of the line being rolled now ("" = not known)
static const char* WheelItemName(void* self, DWORD slot)   // slot 0x25AE wheeled item, 0x25BA stone
{
    __try {
        BYTE* inv = *(BYTE**)((BYTE*)self + 8);
        BYTE* item = inv ? *(BYTE**)(inv + slot) : nullptr;
        BYTE* x = item ? *(BYTE**)(item + 0x34) : nullptr;
        BYTE* ref = x ? *(BYTE**)(x + 0x18) : nullptr;
        if (!ref) return nullptr;
        BYTE* s = ref + 0x10;
        DWORD size = *(DWORD*)(s + 0x14);
        if (size == 0 || size > 127) return nullptr;
        const char* p = *(DWORD*)(s + 0x18) >= 16 ? *(const char**)(s + 4) : (const char*)(s + 4);
        volatile char probe = p[size - 1]; (void)probe;
        return p;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static WheelItemCfg* WheelFind(WheelAll* a, const char* name)
{
    if (!name) return nullptr;
    WheelItemCfg* best = nullptr;
    for (int i = 0; i < a->nItem; i++) {
        WheelItemCfg& it = a->item[i];
        if (!it.prefix) { if (_stricmp(it.name, name) == 0) return &it; continue; }
        if (_strnicmp(it.name, name, it.len) == 0 && (!best || it.len > best->len)) best = &it;
    }
    return best;
}

static WheelCfg* WheelMatch(void* self, char* secOut, size_t secCap)   // wheeled item, then stone, then [wheel]
{
    WheelAll* a = g_wheel;
    if (secOut) secOut[0] = 0;
    if (!a) return nullptr;
    if (a->nItem) {
        WheelItemCfg* it = WheelFind(a, WheelItemName(self, 0x25AE));
        if (!it) it = WheelFind(a, WheelItemName(self, 0x25BA));
        if (it) {
            if (secOut) _snprintf_s(secOut, secCap, _TRUNCATE, "wheel:%s%s", it->name, it->prefix ? "*" : "");
            return it->cfg;
        }
    }
    return a->base;
}

// -- pity state of the spin being rolled now (game thread)
static struct {
    bool fortune; int lines; unsigned __int64 id; bool idOk;   // read at the wheel's entry
    bool decided, active, hit; int spin, have; bool at[12]; PityCfg* cfg;
} g_ps;

static int WheelPart(DWORD key);
static bool PityRead(void* self)                    // stone kind, item lines, ItemDBID (offsets checked at start)
{
    __try {
        BYTE* inv = *(BYTE**)((BYTE*)self + 8);
        BYTE* item = *(BYTE**)(inv + 0x25AE); BYTE* stone = *(BYTE**)(inv + 0x25BA);
        if (!item || !stone) return false;
        BYTE* sref = *(BYTE**)(*(BYTE**)(stone + 0x34) + 0x18);
        g_ps.fortune = sref && (char)*(DWORD*)(sref + 0x2E0) == 2;
        BYTE mag = *(BYTE*)(*(BYTE**)(item + 0x34) + 0x58);
        g_ps.lines = mag ? mag - 1 : 0;
        if (g_ps.fortune) {
            typedef unsigned __int64 (__thiscall* DbIdFn)(void*);
            g_ps.id = (*(DbIdFn*)(*(BYTE**)item + 0x434))(item);
            g_ps.idOk = true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { g_ps.fortune = false; return false; }
}

static void PityDecide(DWORD key)                   // first line of the spin: the item part is known now
{
    g_ps.decided = true;
    PityCfg* p = g_pity;
    if (!p || !p->on || !g_pityBytesOk || !g_ps.fortune || WheelPart(key) != 2 || ((key >> 16) & 0xFF) != 3 || g_ps.lines != p->lines) return;
    g_ps.cfg = p; g_ps.active = true;
    if (!g_ps.idOk || !g_ps.id) {
        QueueLog("Wheel pity: chest without an ItemDBID (%I64u): not counted, at most %d x %s", g_ps.id, p->need - 1, p->opt);
        return;
    }
    char err[96] = "";
    if (!PityFileBump(p->file, g_ps.id, p->guarantee, p->start, g_ps.spin, g_ps.hit, err, sizeof(err))) {
        g_ps.hit = false;
        QueueLog("Wheel pity: item %I64u: counter file %s: %s -> spin not counted, at most %d x %s", g_ps.id, p->file, err, p->need - 1, p->opt);
        return;
    }
    if (g_ps.hit) {                                 // which lines get the option: need of lines, at random
        int idx[12]; for (int i = 0; i < 12; i++) idx[i] = i;
        for (int i = 0; i < p->need; i++) { int j = i + (int)WheelRange((DWORD)(p->lines - i)); int x = idx[i]; idx[i] = idx[j]; idx[j] = x; g_ps.at[idx[i]] = true; }
    }
    QueueLog("Wheel pity: item %I64u spin %d of %d -> %s", g_ps.id, g_ps.spin, p->guarantee,
             g_ps.hit ? "HIT: forced the lines below, counter back to 0" : (g_ps.spin > p->start ? "no hit (window)" : "no hit"));
    if (g_ps.hit) {
        char l[64]; int n = 0;
        for (int i = 0; i < p->lines; i++) if (g_ps.at[i]) n += _snprintf_s(l + n, sizeof(l) - n, _TRUNCATE, "%s%d", n ? "," : "", i + 1);
        QueueLog("Wheel pity: item %I64u: %d x %s on lines %s", g_ps.id, p->need, p->opt, l);
    }
}

static void __cdecl WheelBegin(void* self)
{
    g_wpickN = 0; g_wline = 0; g_wlast[0] = 0;
    memset(&g_ps, 0, sizeof(g_ps));
    if (g_pityBytesOk && g_pity && g_pity->on) PityRead(self);
    g_wcur = WheelMatch(self, g_wcurName, sizeof(g_wcurName));
    if (g_wcur) WheelSetKeep(g_wcur->enabled ? g_wcur->keepLines : 1);
    if (g_wcur && g_wcur->log) {
        const char* n = WheelItemName(self, 0x25AE); const char* st = WheelItemName(self, 0x25BA);
        QueueLog("Wheel: %s with %s (settings [%s])", n ? n : "?", st ? st : "?", g_wcurName[0] ? g_wcurName : "wheel");
    }
}

// success roll: 1 = the wheel works. Server: rand() % 100 <= chance (chance = stone Param2, clamped 5..100)
static int __stdcall WheelSuccess(void* self, int chance)
{
    char sec[80];
    WheelCfg* c = WheelMatch(self, sec, sizeof(sec));
    if (!c || !c->enabled || c->success < 0) {
        int ok = (((int(__cdecl*)())kGameRand)() % 100) <= chance;
        if (c && c->log) QueueLog("Wheel success roll: %s (server, chance %d)", ok ? "works" : "FAILS", chance);
        return ok;
    }
    int ok = (int)WheelRange(10000) < c->success;
    if (c->log) QueueLog("Wheel success roll: %s (%d.%02d%%, [%s])", ok ? "works" : "FAILS", c->success / 100, c->success % 100, sec[0] ? sec : "wheel");
    return ok;
}

static int WheelPart(DWORD key)                    // key = TypeID3 << 24 | TypeID4 << 16 (see 0x5ECDB0)
{
    switch ((key >> 24) & 0xFF) {
    case 6: return 1;                              // weapon
    case 1: case 2: case 3: case 9: case 10: case 11: return 2;   // CH / EU garment, protector, armor
    case 4: return 3;                              // shield
    case 5: case 12: return 4;                     // CH / EU accessory
    }
    return 0;
}

static int WheelSame(const char* s)
{
    for (int i = 0; i < g_wpickN; i++) if (_stricmp(g_wpick[i].name, s) == 0) return g_wpick[i].n;
    return 0;
}

static void WheelNotePick(const char* s)           // counts it for max_same; the value hook reads g_wlast
{
    strncpy_s(g_wlast, s, _TRUNCATE);
    int i = 0;
    for (; i < g_wpickN; i++) if (_stricmp(g_wpick[i].name, s) == 0) break;
    if (i == g_wpickN && g_wpickN < 16) { strncpy_s(g_wpick[i].name, s, _TRUNCATE); g_wpick[i].n = 0; g_wpickN++; }
    if (i < 16) g_wpick[i].n++;
}

static void WheelPickInner(void* mgr, void* edx, DWORD key, void* name)
{
    WheelCfg* c = WheelCur();
    ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
    int line = g_wline++;
    if (c && c->enabled && line < c->nForce && strcmp(c->force[line], "*") != 0) {
        const char* want = c->force[line];
        int tries = 1;
        for (; tries <= 5000 && _stricmp(WheelStr(name), want) != 0; tries++)
            ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
        if (_stricmp(WheelStr(name), want) == 0) {
            WheelNotePick(WheelStr(name));
            if (c->log) QueueLog("Wheel: line %d option %s (force, %d pick%s)", line + 1, want, tries, tries == 1 ? "" : "s");
            return;
        }
        QueueLog("Wheel: line %d: force %s not possible for this item part, picked as usual", line + 1, want);
    }
    int part = WheelPart(key);
    bool rates = c && c->enabled && (c->set[0].n || (part && c->set[part].n));
    if (!c || !c->enabled || (!rates && !c->maxSame)) {
        WheelNotePick(WheelStr(name));
        if (c && c->log) QueueLog("Wheel: line option %s (server weights)", WheelStr(name));
        return;
    }
    int tries = 1; bool kept = false;
    for (; tries <= 200; tries++) {
        const char* s = WheelStr(name);
        int rate = 100; bool found = false;
        if (part) for (int i = 0; i < c->set[part].n; i++) if (_stricmp(c->set[part].opt[i].name, s) == 0) { rate = c->set[part].opt[i].rate; found = true; break; }
        if (!found) for (int i = 0; i < c->set[0].n; i++) if (_stricmp(c->set[0].opt[i].name, s) == 0) { rate = c->set[0].opt[i].rate; break; }
        bool rateOk = rate >= c->maxRate || (rate > 0 && (int)WheelRange((DWORD)c->maxRate) < rate);
        bool sameOk = !c->maxSame || WheelSame(s) < c->maxSame;
        if (rateOk && sameOk) break;
        if (tries == 200) { kept = true; break; }
        ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
    }
    const char* s = WheelStr(name);
    WheelNotePick(s);
    if (c->log) QueueLog("Wheel: line option %s (%d pick%s%s)", s, tries, tries == 1 ? "" : "s",
                         kept ? ", nothing else allowed for this item: kept" : "");
}

static void __fastcall WheelPick(void* mgr, void* edx, DWORD key, void* name)
{
    int line = g_wline;
    if (!g_ps.decided) PityDecide(key);
    if (!g_ps.active) { WheelPickInner(mgr, edx, key, name); return; }
    PityCfg* p = g_ps.cfg;
    if (g_ps.hit && line < 12 && g_ps.at[line]) {   // a forced line
        g_wline = line + 1;
        int tries = 1;
        ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
        for (; tries < 5000 && _stricmp(WheelStr(name), p->opt) != 0; tries++) ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
        if (_stricmp(WheelStr(name), p->opt) == 0) g_ps.have++;
        else QueueLog("Wheel pity: %s not possible on this chest (DB weights), line %d stays %s", p->opt, line + 1, WheelStr(name));
        WheelNotePick(WheelStr(name));
        return;
    }
    // any other line: the usual pick, but not the option once it may not come again
    bool allowed = !g_ps.hit && g_ps.have < p->need - 1;
    struct { char name[48]; int n; } snap[16]; int snapN = g_wpickN;
    memcpy(snap, g_wpick, sizeof(snap));
    for (int i = 0; i < 200; i++) {
        memcpy(g_wpick, snap, sizeof(snap)); g_wpickN = snapN; g_wline = line;
        WheelPickInner(mgr, edx, key, name);
        if (allowed || _stricmp(WheelStr(name), p->opt) != 0) break;
    }
    if (!allowed && _stricmp(WheelStr(name), p->opt) == 0) {   // the usual rules only give the option: server pick without it
        for (int i = 0; i < 5000 && _stricmp(WheelStr(name), p->opt) == 0; i++) ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
        memcpy(g_wpick, snap, sizeof(snap)); g_wpickN = snapN;
        WheelNotePick(WheelStr(name));
    }
    g_wline = line + 1;
    if (_stricmp(WheelStr(name), p->opt) == 0) g_ps.have++;
}

static void FourCC(DWORD v, char* out)   // 0x737472 -> "str"
{
    int n = 0;
    for (int sh = 24; sh >= 0; sh -= 8) { char ch = (char)((v >> sh) & 0xFF); if (ch) out[n++] = (char)tolower((BYTE)ch); }
    out[n] = 0;
}

static DWORD __fastcall WheelValue(void* obj, void* edx)
{
    WheelCfg* c = WheelCur();
    DWORD* o = (DWORD*)obj;
    WheelValueFn orig = *(WheelValueFn*)(o[0] + 8);
    char opt[48]; strcpy_s(opt, g_wlast); g_wlast[0] = 0;   // a value call without a pick before it (one-line wheel): ""
    if (c && c->enabled && c->nAmt && o[0] == kValueListVt) {
        char f[8]; FourCC(o[1], f);
        const WheelAmt* am = nullptr;
        if (opt[0]) for (int i = 0; i < c->nAmt; i++) if (c->amt[i].isName && _stricmp(c->amt[i].key, opt) == 0) { am = &c->amt[i]; break; }
        if (!am) for (int i = 0; i < c->nAmt; i++) if (!c->amt[i].isName && strcmp(c->amt[i].key, f) == 0) { am = &c->amt[i]; break; }
        if (am) {
            DWORD* b = (DWORD*)o[5]; DWORD* e = (DWORD*)o[6];
            int n = (b && e > b) ? (int)(e - b) : 0;
            DWORD v = 0; bool ok = true;
            if (am->mode == 1) v = (DWORD)am->a;
            else if (n <= 0) ok = false;
            else if (am->mode == 2 || am->mode == 3) {
                v = b[0];
                for (int i = 1; i < n; i++) if (am->mode == 2 ? b[i] > v : b[i] < v) v = b[i];
            } else {
                DWORD in[64]; int m = 0;
                for (int i = 0; i < n && m < 64; i++) if ((int)b[i] >= am->a && (int)b[i] <= am->b) in[m++] = b[i];
                if (m) v = in[WheelRange((DWORD)m)];
                else v = (DWORD)(am->a + (int)WheelRange((DWORD)(am->b - am->a + 1)));   // none in the list: any number
            }
            if (ok) {
                if (c->log) QueueLog("Wheel: line value %lu (%s, amount_%s)", v, opt[0] ? opt : f, am->key);
                return v;
            }
        }
    }
    if (!c || !c->enabled || o[0] != kValueListVt || (!c->nVals && !c->nFcc)) {
        DWORD v = orig(obj, edx);
        if (c && c->log) QueueLog("Wheel: line value %lu (server)", v);
        return v;
    }
    char f[8]; FourCC(o[1], f);
    const int* w = c->vals; int nw = c->nVals;
    for (int i = 0; i < c->nFcc; i++) if (strcmp(c->fcc[i].fcc, f) == 0) { w = c->fcc[i].w; nw = c->fcc[i].n; break; }
    DWORD* b = (DWORD*)o[5]; DWORD* e = (DWORD*)o[6];
    int n = (b && e > b) ? (int)(e - b) : 0;
    if (!nw || n <= 0) {
        DWORD v = orig(obj, edx);
        if (c->log) QueueLog("Wheel: line value %lu (%s, server)", v, f);
        return v;
    }
    DWORD sum = 0;
    for (int i = 0; i < n; i++) sum += (DWORD)w[i < nw ? i : nw - 1];
    if (!sum) { DWORD v = orig(obj, edx); if (c->log) QueueLog("Wheel: line value %lu (%s, weights all 0, server)", v, f); return v; }
    DWORD r = WheelRange(sum), acc = 0; int pick = n - 1;
    for (int i = 0; i < n; i++) { acc += (DWORD)w[i < nw ? i : nw - 1]; if (r < acc) { pick = i; break; } }
    if (c->log) QueueLog("Wheel: line value %lu (%s, position %d of %d, dbghelp.ini)", b[pick], f, pick + 1, n);
    return b[pick];
}

// -- install

static bool WheelCallTo(DWORD at, DWORD expectTarget)
{
    const BYTE* p = (const BYTE*)at;
    return p[0] == 0xE8 && at + 5 + *(const LONG*)(p + 1) == expectTarget;
}

static void InstallWheel()
{
    static const BYTE v1[5] = { 0x8B, 0x42, 0x08, 0xFF, 0xD0 };
    static const BYTE v2[7] = { 0x8B, 0x50, 0x08, 0x8B, 0xCE, 0xFF, 0xD2 };
    static const BYTE entry[7] = { 0x6A, 0xFF, 0x68, 0x2B, 0xD2, 0xCC, 0x00 };
    static const BYTE keep[2] = { 0x75, 0x18 };
    static const BYTE roll[19] = { 0xE8, 0, 0, 0, 0, 0x99, 0xB9, 0x64, 0, 0, 0, 0xF7, 0xF9, 0x3B, 0x54, 0x24, 0x14, 0x7E, 0x7F };
    if (memcmp((void*)kWheelEntry, entry, 7) != 0 || memcmp((void*)kWheelKeepJnz, keep, 2) != 0 ||
        !WheelCallTo(kWheelRoll, kGameRand) || memcmp((const BYTE*)kWheelRoll + 5, roll + 5, 14) != 0 ||
        !WheelCallTo(kWheelCountCall, kWheelCountFn) || !WheelCallTo(kWheelPickCall, kWheelPickFn) ||
        memcmp((void*)kWheelValue1, v1, 5) != 0 || memcmp((void*)kWheelValue2, v2, 7) != 0 ||
        *(const DWORD*)(kValueListVt + 8) != 0x00916D40) {
        Log("Wheel rates NOT installed: unexpected bytes (wrong exe or another hook)");
        return;
    }
    // entry stub: push ecx / push ecx / call WheelBegin / add esp,4 / pop ecx / push -1 / push 0x00CCD22B / jmp 0x5ED817
    BYTE* st = (BYTE*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!st) { Log("Wheel rates NOT installed: VirtualAlloc failed"); return; }
    BYTE* o = st;
    *o++ = 0x51; *o++ = 0x51;
    *o++ = 0xE8; *(LONG*)o = (LONG)((DWORD)&WheelBegin - (DWORD)(o + 4)); o += 4;
    *o++ = 0x83; *o++ = 0xC4; *o++ = 0x04;
    *o++ = 0x59;
    memcpy(o, entry, 7); o += 7;
    *o++ = 0xE9; *(LONG*)o = (LONG)((kWheelEntry + 7) - (DWORD)(o + 4)); o += 4;
    BYTE b[7];
    b[0] = 0xE9; *(LONG*)(b + 1) = (LONG)((DWORD)st - (kWheelEntry + 5)); b[5] = 0x90; b[6] = 0x90;
    bool okEntry = PatchBytes(kWheelEntry, b, 7);
    b[0] = 0xE8; *(LONG*)(b + 1) = (LONG)((DWORD)&WheelCount - (kWheelCountCall + 5));
    bool ok = PatchBytes(kWheelCountCall, b, 5);
    *(LONG*)(b + 1) = (LONG)((DWORD)&WheelPick - (kWheelPickCall + 5));
    ok = PatchBytes(kWheelPickCall, b, 5) && ok;
    *(LONG*)(b + 1) = (LONG)((DWORD)&WheelValue - (kWheelValue1 + 5));
    ok = PatchBytes(kWheelValue1, b, 5) && ok;
    b[0] = 0x8B; b[1] = 0xCE; b[2] = 0xE8;                                    // mov ecx,esi / call WheelValue
    *(LONG*)(b + 3) = (LONG)((DWORD)&WheelValue - (kWheelValue2 + 7));
    ok = PatchBytes(kWheelValue2, b, 7) && ok && okEntry;
    // success roll: push esi / push [esp+18] / call WheelSuccess / test eax,eax / jnz 0x5E79A5 / nop
    BYTE r[19]; BYTE* q = r;
    *q++ = 0x56; *q++ = 0xFF; *q++ = 0x74; *q++ = 0x24; *q++ = 0x18;
    *q++ = 0xE8; *(LONG*)q = (LONG)((DWORD)&WheelSuccess - (kWheelRoll + (q + 4 - r))); q += 4;
    *q++ = 0x85; *q++ = 0xC0;
    *q++ = 0x0F; *q++ = 0x85; *(LONG*)q = (LONG)(kWheelRollOk - (kWheelRoll + (q + 4 - r))); q += 4;
    *q++ = 0x90;
    ok = PatchBytes(kWheelRoll, r, 19) && ok;
    g_wheelHooked = ok;
    static const BYTE pk1[8] = { 0x8B, 0x80, 0xE0, 0x02, 0x00, 0x00, 0x3C, 0x01 };   // 0x5ED8E7 stone ref +0x2E0 (Param3), cmp al,1
    static const BYTE pk2[8] = { 0x8B, 0x82, 0x34, 0x04, 0x00, 0x00, 0x8B, 0xCE };   // 0x5EC76D wheeled item vf+0x434 (ItemDBID)
    static const BYTE pk3[6] = { 0x8B, 0x41, 0x34, 0x8A, 0x40, 0x58 };               // 0x54AB90 lines = (item+0x34)->+0x58 - 1
    g_pityBytesOk = ok && memcmp((void*)0x5ED8E7, pk1, 8) == 0 && memcmp((void*)0x5EC76D, pk2, 8) == 0 && memcmp((void*)0x54AB90, pk3, 6) == 0;
    if (ok && !g_pityBytesOk) Log("Wheel pity NOT installed: unexpected bytes at 0x5ED8E7 / 0x5EC76D / 0x54AB90 (pity stays off)");
    WheelApplyKeep();
    Log(ok ? "Wheel hooked (entry 0x005ED810, success roll 0x005E7913, keep rule 0x005ED926, line count 0x%08X, option 0x%08X, value 0x%08X / 0x%08X)"
           : "Wheel rates: patch FAILED at one of 0x%08X 0x%08X 0x%08X 0x%08X", kWheelCountCall, kWheelPickCall, kWheelValue1, kWheelValue2);
}
