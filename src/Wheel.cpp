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

struct WheelOpt { char name[48]; int rate; };
struct WheelFcc { char fcc[8]; int n; int w[16]; };
struct WheelOptSet { WheelOpt opt[48]; int n; };
static const char* kPartName[5] = { "options", "options_weapon", "options_armor", "options_shield", "options_accessory" };
struct WheelCfg {
    bool enabled;
    int  lines[5][10]; bool hasLines[5];           // [grade 1..4][2..11 lines]
    WheelOptSet set[5]; int maxRate;               // [0] options=, [1..4] per item part
    int  maxSame, keepLines, gradeOf[4];           // gradeOf[plain, star, moon, sun]
    int  vals[16]; int nVals;                      // values=
    WheelFcc fcc[16]; int nFcc;                    // values_<fourcc>=
    bool log;
};
static WheelCfg* volatile g_wheel = nullptr;       // swapped whole on reload (old copies are kept: tiny, rare)
static const char* kGradeName[5] = { "?", "normal", "magic", "rare", "legend" };

static DWORD g_wrng = 0;
static DWORD WheelRand()                           // xorshift32 (game thread)
{
    if (!g_wrng) { LARGE_INTEGER q; QueryPerformanceCounter(&q); g_wrng = q.LowPart ^ GetTickCount() ^ 0x9E3779B9; if (!g_wrng) g_wrng = 1; }
    g_wrng ^= g_wrng << 13; g_wrng ^= g_wrng >> 17; g_wrng ^= g_wrng << 5;
    return g_wrng;
}
static DWORD WheelRange(DWORD n) { return n ? (DWORD)(((unsigned __int64)WheelRand() * n) >> 32) : 0; }  // 0..n-1

static int ParseInts(const char* s, int* out, int max)
{
    int n = 0; char buf[512]; strncpy_s(buf, s, _TRUNCATE);
    char* ctx = nullptr;
    for (char* t = strtok_s(buf, ", \t", &ctx); t && n < max; t = strtok_s(nullptr, ", \t", &ctx)) {
        int v = atoi(t); out[n++] = v < 0 ? 0 : v;
    }
    return n;
}

static bool g_wheelHooked = false;
static void WheelApplyKeep()                       // keep_lines -> the jnz at 0x5ED926 (worker thread / DllMain)
{
    WheelCfg* c = g_wheel;
    if (!g_wheelHooked || !c) return;
    int mode = c->enabled ? c->keepLines : 1;
    static const BYTE b[3][2] = { { 0xEB, 0x18 }, { 0x75, 0x18 }, { 0x90, 0x90 } };
    if (memcmp((void*)kWheelKeepJnz, b[mode], 2) == 0) return;
    DWORD old;
    if (!VirtualProtect((void*)kWheelKeepJnz, 2, PAGE_EXECUTE_READWRITE, &old)) return;
    InterlockedExchange16((SHORT volatile*)kWheelKeepJnz, *(const SHORT*)b[mode]);   // one 2-byte write
    VirtualProtect((void*)kWheelKeepJnz, 2, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)kWheelKeepJnz, 2);
}

static void WheelLoadSettings(const char* ini, bool first)
{
    WheelCfg* c = (WheelCfg*)calloc(1, sizeof(WheelCfg));
    if (!c) return;
    char buf[1024], line[1600]; int len = 0;
    line[0] = 0;
    static const char* keys[5] = { nullptr, "lines_normal", "lines_magic", "lines_rare", "lines_legend" };
    for (int g = 1; g <= 4; g++) {
        GetPrivateProfileStringA("wheel", keys[g], "", buf, sizeof(buf), ini);
        int v[10] = {}; int n = ParseInts(buf, v, 10), sum = 0;
        for (int i = 0; i < n; i++) sum += v[i];
        if (n && sum > 0) {
            memcpy(c->lines[g], v, sizeof(v)); c->hasLines[g] = true;
            len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " %s=", kGradeName[g]);
            for (int i = 0; i < 10; i++)
                len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, "%s%d", i ? "," : "", v[i]);
        } else if (n) {
            Log("Wheel: %s ignored (all zero)", keys[g]);
        }
    }
    c->maxRate = 100;
    for (int s = 0; s < 5; s++) {
        GetPrivateProfileStringA("wheel", kPartName[s], "", buf, sizeof(buf), ini);
        WheelOptSet& set = c->set[s];
        char* ctx = nullptr; bool any = false;
        for (char* t = strtok_s(buf, ", \t", &ctx); t && set.n < 48; t = strtok_s(nullptr, ", \t", &ctx)) {
            char* colon = strchr(t, ':');
            if (!colon || colon == t) { Log("Wheel: %s entry '%s' ignored (use NAME:percent)", kPartName[s], t); continue; }
            *colon = 0;
            WheelOpt& o = set.opt[set.n++];
            strncpy_s(o.name, t, _TRUNCATE); _strupr_s(o.name);
            o.rate = atoi(colon + 1); if (o.rate < 0) o.rate = 0;
            if (o.rate > c->maxRate) c->maxRate = o.rate;
            len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, "%s%s:%d%%", any ? "," : (s ? " | " : " "), o.name, o.rate);
            if (!any && s) { /* label the part */ }
            any = true;
        }
        if (any && s) len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " (%s)", kPartName[s] + 8);
    }
    GetPrivateProfileStringA("wheel", "values", "", buf, sizeof(buf), ini);
    c->nVals = ParseInts(buf, c->vals, 16);
    if (c->nVals) len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " values=%s", buf);
    // values_<fourcc>: scan the section's keys
    char keysBuf[4096];
    DWORD kn = GetPrivateProfileStringA("wheel", nullptr, "", keysBuf, sizeof(keysBuf), ini);
    for (const char* k = keysBuf; kn && *k && c->nFcc < 16; k += strlen(k) + 1) {
        if (_strnicmp(k, "values_", 7) != 0 || !k[7] || strlen(k + 7) > 4) continue;
        GetPrivateProfileStringA("wheel", k, "", buf, sizeof(buf), ini);
        WheelFcc& f = c->fcc[c->nFcc];
        f.n = ParseInts(buf, f.w, 16);
        if (!f.n) continue;
        strncpy_s(f.fcc, k + 7, _TRUNCATE); _strlwr_s(f.fcc);
        c->nFcc++;
        len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " %s=%s", k, buf);
    }
    c->log = GetPrivateProfileIntA("wheel", "log", 0, ini) != 0;
    c->enabled = GetPrivateProfileIntA("wheel", "enabled", 1, ini) != 0;
    c->maxSame = (int)GetPrivateProfileIntA("wheel", "max_same", 0, ini); if (c->maxSame < 0) c->maxSame = 0;
    c->keepLines = (int)GetPrivateProfileIntA("wheel", "keep_lines", 1, ini);
    if (c->keepLines < 0 || c->keepLines > 2) { Log("Wheel: keep_lines=%d ignored (0, 1 or 2)", c->keepLines); c->keepLines = 1; }
    static const char* sealKey[4] = { "grade_plain", "grade_star", "grade_moon", "grade_sun" };
    for (int i = 0; i < 4; i++) {
        c->gradeOf[i] = i + 1;                       // server: plain normal, star magic, moon rare, sun legend
        GetPrivateProfileStringA("wheel", sealKey[i], "", buf, sizeof(buf), ini);
        if (!buf[0]) continue;
        int g = 0;
        for (int k = 1; k <= 4; k++) if (_stricmp(buf, kGradeName[k]) == 0) g = k;
        if (!g) { Log("Wheel: %s=%s ignored (normal, magic, rare or legend)", sealKey[i], buf); continue; }
        c->gradeOf[i] = g;
        if (g != i + 1) len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " %s=%s", sealKey[i], kGradeName[g]);
    }
    if (c->maxSame) len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " max_same=%d", c->maxSame);
    if (c->keepLines != 1) len += _snprintf_s(line + len, sizeof(line) - len, _TRUNCATE, " keep_lines=%d", c->keepLines);
    WheelCfg* old = (WheelCfg*)InterlockedExchangePointer((void* volatile*)&g_wheel, c);
    (void)old;   // kept: the game thread may still be reading it
    if (!c->enabled) Log("%s: wheel = server's own (enabled=0)", first ? "Settings" : "Settings reloaded");
    else Log("%s: wheel%s%s", first ? "Settings" : "Settings reloaded", len ? line : " = server's own (no [wheel] keys)",
             c->log ? " log=1" : "");
    WheelApplyKeep();
}

// -- the four hooks (game thread)

typedef BYTE  (__fastcall* WheelCountFn)(void* mgr, void* edx, int tier, int rarity);
typedef void  (__fastcall* WheelPickFn)(void* mgr, void* edx, DWORD key, void* name);
typedef DWORD (__fastcall* WheelValueFn)(void* obj, void* edx);

static BYTE __fastcall WheelCount(void* mgr, void* edx, int tier, int rarity)
{
    WheelCfg* c = g_wheel;
    int seal = (BYTE)rarity == 0 ? 0 : tier + 1;   // plain, star (A), moon (B), sun (C)
    int grade = seal >= 0 && seal <= 3 ? seal + 1 : 0;
    if (c && c->enabled && grade) {
        grade = c->gradeOf[seal];
        if (grade == 1) rarity = 0; else { tier = grade - 2; rarity = 1; }   // the server's table for that grade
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
static void __cdecl WheelBegin() { g_wpickN = 0; }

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

static void __fastcall WheelPick(void* mgr, void* edx, DWORD key, void* name)
{
    WheelCfg* c = g_wheel;
    ((WheelPickFn)kWheelPickFn)(mgr, edx, key, name);
    int part = WheelPart(key);
    bool rates = c && c->enabled && (c->set[0].n || (part && c->set[part].n));
    if (!c || !c->enabled || (!rates && !c->maxSame)) {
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
    int i = 0;
    for (; i < g_wpickN; i++) if (_stricmp(g_wpick[i].name, s) == 0) break;
    if (i == g_wpickN && g_wpickN < 16) { strncpy_s(g_wpick[i].name, s, _TRUNCATE); g_wpick[i].n = 0; g_wpickN++; }
    if (i < 16) g_wpick[i].n++;
    if (c->log) QueueLog("Wheel: line option %s (%d pick%s%s)", s, tries, tries == 1 ? "" : "s",
                         kept ? ", nothing else allowed for this item: kept" : "");
}

static void FourCC(DWORD v, char* out)   // 0x737472 -> "str"
{
    int n = 0;
    for (int sh = 24; sh >= 0; sh -= 8) { char ch = (char)((v >> sh) & 0xFF); if (ch) out[n++] = (char)tolower((BYTE)ch); }
    out[n] = 0;
}

static DWORD __fastcall WheelValue(void* obj, void* edx)
{
    WheelCfg* c = g_wheel;
    DWORD* o = (DWORD*)obj;
    WheelValueFn orig = *(WheelValueFn*)(o[0] + 8);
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
    if (memcmp((void*)kWheelEntry, entry, 7) != 0 || memcmp((void*)kWheelKeepJnz, keep, 2) != 0 ||
        !WheelCallTo(kWheelCountCall, kWheelCountFn) || !WheelCallTo(kWheelPickCall, kWheelPickFn) ||
        memcmp((void*)kWheelValue1, v1, 5) != 0 || memcmp((void*)kWheelValue2, v2, 7) != 0 ||
        *(const DWORD*)(kValueListVt + 8) != 0x00916D40) {
        Log("Wheel rates NOT installed: unexpected bytes (wrong exe or another hook)");
        return;
    }
    // entry stub: push ecx / call WheelBegin / pop ecx / push -1 / push 0x00CCD22B / jmp 0x5ED817
    BYTE* st = (BYTE*)VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!st) { Log("Wheel rates NOT installed: VirtualAlloc failed"); return; }
    BYTE* o = st;
    *o++ = 0x51;
    *o++ = 0xE8; *(LONG*)o = (LONG)((DWORD)&WheelBegin - (DWORD)(o + 4)); o += 4;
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
    g_wheelHooked = ok;
    WheelApplyKeep();
    Log(ok ? "Wheel hooked (entry 0x005ED810, keep rule 0x005ED926, line count 0x%08X, option 0x%08X, value 0x%08X / 0x%08X)"
           : "Wheel rates: patch FAILED at one of 0x%08X 0x%08X 0x%08X 0x%08X", kWheelCountCall, kWheelPickCall, kWheelValue1, kWheelValue2);
}
