// Flag / Devil blues: how many blues a magic stone may put on a Flag (avatar_extra, 3/1/13/4), a
// Devil's Spirit (NASRUN, avatar_special_armlet, 3/1/14/1; until v6.6 this took the 13/3 avatar attach,
// which is not the Devil on this server) or (v6.9) a job suit (3/1/7/1, 7/2, 7/3, 7/6, 7/7; groups
// trader = 7/1 + 7/6, hunter = 7/3 + 7/7, thief = 7/2, see 0x9177A6). Included by GsSilk.cpp.
//
// How a magic stone adds a blue in SR_GameServer (image base 0x480000):
//   - CEnchant_EnchantMagicStone (vtable 0xDD812C) slot 10 = 0x5EF620 (_BlessItem). Target item = [this+8]+0x25AE.
//   - It finds the stone's blue by name (stone Desc1_128) and checks that blue's AvailItemGroup against the item
//     (0x90D470 -> 0x916E70): new _RefMagicOpt rows with AvailItemGroup avatar_extra / avatar_special_armlet pass.
//   - The blue count limit is 0x54AC60 thiscall(item) -> al: 0 when the item type can't take blues, else 12
//     (MaxMagicOptCount is NOT used here). _BlessItem calls it twice:
//       0x5EF695  call 0x54AC60 / cmp bl,al / ja fail            (bl = blues on the item now)
//       0x5EFA59  call 0x54AC60 / cmp [esp+13],al / jae fail     (only when the blue is new on the item)
//   - A blue the item already has (same FourCC) is replaced (0x54B220), not added, so it does not count.
// The DLL points those two calls (only those) at FdMaxHook: Flags, Devils and job suits get [flag_devil]
// flag_max / devil_max / job_max,
// everything else gets the original value. Weapons, armour and other avatars are not changed.
// Packed TypeID: [[item+0x34]+0x18]+0x80: bits 4-9 TID1, 10-15 TID2, byte 2 TID3, byte 3 TID4.

static const DWORD kFdMaxFn    = 0x0054AC60;
static const DWORD kFdCalls[2] = { 0x005EF695, 0x005EFA59 };
static volatile LONG g_fdOn = 1, g_fdFlag = 4, g_fdDevil = 4, g_fdJob = 4;
static volatile LONG g_fdJob8 = 0;   // v7.3: 1 = the 8 Flag/Devil Gemini stones (595-602) also work on job suits
static volatile LONG g_fdLogEach = 0;
static const DWORD kFdGeminiFirst = 595, kFdGeminiLast = 604;   // MATTR_GEMINI_* in _RefMagicOpt
// v7.2: 603 MATTR_GEMINI_JOB_STR, 604 MATTR_GEMINI_JOB_INT (job suits only); they count in job_max like the other 8.
static const DWORD kFdJobStr = 603, kFdJobInt = 604;

static int __cdecl FdMax(BYTE* item, DWORD orig)
{
    BYTE r = (BYTE)orig;
    if (!r || !g_fdOn) return r;
    DWORD t = 0;
    __try {
        BYTE* data = *(BYTE**)(item + 0x34);
        BYTE* ref = data ? *(BYTE**)(data + 0x18) : nullptr;
        if (!ref) return r;
        t = *(DWORD*)(ref + 0x80);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return r; }
    if (((t >> 4) & 0x3F) != 3 || ((t >> 10) & 0x3F) != 1) return r;
    BYTE tid3 = (BYTE)(t >> 16), tid4 = (BYTE)(t >> 24);
    bool job = tid3 == 7 && (tid4 == 1 || tid4 == 2 || tid4 == 3 || tid4 == 6 || tid4 == 7);
    LONG cap = tid3 == 13 && tid4 == 4 ? g_fdFlag : tid3 == 14 && tid4 == 1 ? g_fdDevil : job ? g_fdJob : -1;
    if (cap < 0) return r;
    // v6.7: the cap is for Gemini blues only. _BlessItem compares it with ALL blues on the item
    // (count byte data+0x58, entries data+0x60, 8 bytes: low dword option ID, high dword value), and those
    // include the item's own blues (Flag: MATTR_STR/INT_AVATAR) and empty 0 entries (2026-12-20: Flag 565 =
    // 0, 232, 233, 595 -> full after 1 Gemini stone). So add every non-Gemini entry to the cap.
    LONG others = 0;
    __try {
        BYTE* data = *(BYTE**)(item + 0x34);
        BYTE n = data[0x58];
        for (BYTE i = 0; i < n && i < 12; i++) {
            DWORD id = *(DWORD*)(data + 0x60 + i * 8);
            if (id < kFdGeminiFirst || id > kFdGeminiLast) others++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { others = 0; }
    LONG lim = cap + others;
    if (lim > r) lim = r;   // never more than the game allows (12)
    if (g_fdLogEach) Log("Flag/Devil blues: %u/%u item, Gemini cap %ld + %ld other = limit %ld (game: %u)", tid3, tid4, cap, others, lim, r);
    return (int)(BYTE)lim;
}

// Called like 0x54AC60: thiscall, ECX = item, result in AL. Keeps EBX/ESI/EDI/EBP (FdMax is C code).
__declspec(naked) static void FdMaxHook()
{
    __asm {
        push ecx                // item (0x54AC60 may change ECX)
        mov eax, kFdMaxFn
        call eax                // original limit -> al
        pop ecx
        push eax
        push ecx
        call FdMax
        add esp, 8
        ret
    }
}

// ---- v6.8: random value for the Gemini blues
// The value of a new blue comes from the blue's value object: 0x5EF9DE call eax (vfunc +8 of [ebx+0x10]) ->
// mov [esp+0x14], eax. For avatar-style blues (Param1 = FourCC like 'stra') it is always Param4, the max (every Flag
// in the DB has MATTR_STR_AVATAR 9). ebx = the chosen _RefMagicOpt row, word [ebx] = its ID (0x5EF8E0).
// For 595-602 we roll min..max instead; min per blue from [flag_devil] roll_min (STR,INT,HR,MDIA,HP,MP,DRUA,ER).
static const DWORD kFdValueAt = 0x005EF9DE;          // FF D0 89 44 24 14
static const DWORD kFdValueBack = kFdValueAt + 6;
static volatile LONG g_fdRoll = 1;
static volatile LONG g_fdMin[8] = { 1, 1, 1, 1, 100, 100, 1, 1 };

// v7.2: job suit stones. Max value by the suit's job level: _RefObjCommon ReqLevelType1..4 / ReqLevel1..4 are at
// ref+0xB4 + i*8 (DWORD type, BYTE level; loader 0x85CE57, checker 0x85CEBD). Types 2/3/4 = trader/thief/hunter job
// level. [flag_devil] job_tiers = "level:max,..." ascending: the first level >= the suit's job level wins.
static volatile LONG g_fdTierN = 5;
static LONG g_fdTierLv[16] = { 1, 10, 20, 30, 255 };
static LONG g_fdTierMax[16] = { 1, 2, 4, 8, 10 };

static int FdJobLevel(BYTE* item)   // -1 = not a job suit
{
    __try {
        BYTE* data = item ? *(BYTE**)(item + 0x34) : nullptr;
        BYTE* ref = data ? *(BYTE**)(data + 0x18) : nullptr;
        if (!ref) return -1;
        DWORD t = *(DWORD*)(ref + 0x80);
        if (((t >> 4) & 0x3F) != 3 || ((t >> 10) & 0x3F) != 1 || ((t >> 16) & 0xFF) != 7) return -1;
        int lv = 0;
        for (int i = 0; i < 4; i++) {
            LONG type = *(LONG*)(ref + 0xB4 + i * 8);
            BYTE l = *(ref + 0xB8 + i * 8);
            if (type >= 2 && type <= 4 && l > lv) lv = l;
        }
        return lv;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return -1; }
}

static int FdJobTier(int lv)
{
    LONG n = g_fdTierN;
    for (LONG i = 0; i < n; i++)
        if (lv <= g_fdTierLv[i]) return (int)g_fdTierMax[i];
    return n > 0 ? (int)g_fdTierMax[n - 1] : 10;
}

static int FdRollRange(LONG lo, int hi)
{
    if (lo < 1) lo = 1;
    if (lo >= hi) return hi;
    unsigned int r = 0;
    if (rand_s(&r) != 0) r = GetTickCount();
    return (int)(lo + r % (unsigned int)(hi - lo + 1));
}

static int __cdecl FdRollValue(DWORD id, int value, BYTE* item)
{
    id &= 0xFFFF;
    if (id == kFdJobStr || id == kFdJobInt) {
        int lv = FdJobLevel(item);
        if (lv < 0) return value;
        int hi = FdJobTier(lv);
        int v = g_fdRoll ? FdRollRange(1, hi) : hi;
        if (g_fdLogEach) Log("Flag/Devil blues: job blue %u, suit job level %d -> rolled %d (range 1..%d)", id, lv, v, hi);
        return v;
    }
    if (!g_fdRoll || id < kFdGeminiFirst || id > kFdGeminiLast) return value;
    LONG lo = g_fdMin[id - kFdGeminiFirst];
    if (lo < 1) lo = 1;
    if (lo >= value) return value;
    unsigned int r = 0;
    if (rand_s(&r) != 0) r = GetTickCount();
    int v = (int)(lo + r % (unsigned int)(value - lo + 1));
    if (g_fdLogEach) Log("Flag/Devil blues: blue %u rolled %d (range %ld..%d)", id, v, lo, value);
    return v;
}

__declspec(naked) static void FdValueHook()
{
    __asm {
        call eax                    // original: value of the new blue -> eax
        pushad
        push esi                    // target item (_BlessItem keeps it in esi from 0x5EF7E4 on)
        push eax
        movzx ecx, word ptr [ebx]   // _RefMagicOpt ID
        push ecx
        call FdRollValue
        add esp, 12
        mov [esp + 0x1C], eax       // the eax that popad restores
        popad
        mov [esp + 0x14], eax       // original: mov [esp+0x14], eax
        jmp dword ptr [kFdValueBack]
    }
}

static void InstallFdRoll()
{
    BYTE* p = (BYTE*)kFdValueAt;
    static const BYTE want[6] = { 0xFF, 0xD0, 0x89, 0x44, 0x24, 0x14 };
    __try {
        if (memcmp(p, want, 6) != 0) {
            Log("Flag/Devil blues: random value NOT installed: 0x%08X is %02X %02X %02X (wrong exe or another hook)",
                kFdValueAt, p[0], p[1], p[2]);
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("Flag/Devil blues: random value NOT installed: not readable"); return; }
    DWORD old;
    if (!VirtualProtect(p, 6, PAGE_EXECUTE_READWRITE, &old)) { Log("Flag/Devil blues: VirtualProtect failed at 0x%08X", kFdValueAt); return; }
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = (DWORD)&FdValueHook - (kFdValueAt + 5);
    p[5] = 0x90;
    VirtualProtect(p, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 6);
    Log("Flag/Devil blues: random value hooked (0x%08X)", kFdValueAt);
}

static void FdLoadSettings(const char* ini, bool first)
{
    LONG roll = (LONG)GetPrivateProfileIntA("flag_devil", "random", first ? 1 : g_fdRoll, ini) != 0;
    InterlockedExchange(&g_fdRoll, roll);
    char mins[128] = "";
    GetPrivateProfileStringA("flag_devil", "roll_min", "", mins, sizeof(mins), ini);
    if (mins[0]) {
        LONG v[8]; int n = sscanf_s(mins, "%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
        if (n == 8) { for (int i = 0; i < 8; i++) InterlockedExchange(&g_fdMin[i], v[i] < 1 ? 1 : v[i]); }
        else Log("Flag/Devil blues: ignored roll_min=%s (want 8 numbers: STR,INT,HR,MDIA,HP,MP,DRUA,ER)", mins);
    }
    char tiers[256] = "";
    GetPrivateProfileStringA("flag_devil", "job_tiers", "", tiers, sizeof(tiers), ini);
    if (tiers[0]) {
        LONG lv[16], mx[16]; int n = 0; bool ok = true; const char* q = tiers;
        while (*q && n < 16) {
            int used = 0;
            if (sscanf_s(q, " %ld : %ld%n", &lv[n], &mx[n], &used) != 2 || mx[n] < 1 || (n && lv[n] <= lv[n - 1])) { ok = false; break; }
            n++; q += used;
            while (*q == ' ' || *q == ',') q++;
        }
        if (ok && n && !*q) {
            InterlockedExchange(&g_fdTierN, 0);
            for (int i = 0; i < n; i++) { g_fdTierLv[i] = lv[i]; g_fdTierMax[i] = mx[i]; }
            InterlockedExchange(&g_fdTierN, n);
        } else Log("Flag/Devil blues: ignored job_tiers=%s (want level:max,... with rising levels, max >= 1)", tiers);
    }
    {
        char b[256] = ""; size_t o = 0;
        for (LONG i = 0; i < g_fdTierN && o < sizeof(b) - 16; i++)
            o += sprintf_s(b + o, sizeof(b) - o, "%s%ld:%ld", i ? "," : "", g_fdTierLv[i], g_fdTierMax[i]);
        Log("Flag/Devil blues: job stone tiers (job level:max) %s", b);
    }
    Log("Flag/Devil blues: random=%ld roll_min=%ld,%ld,%ld,%ld,%ld,%ld,%ld,%ld", roll, g_fdMin[0], g_fdMin[1], g_fdMin[2],
        g_fdMin[3], g_fdMin[4], g_fdMin[5], g_fdMin[6], g_fdMin[7]);

    LONG on    = (LONG)GetPrivateProfileIntA("flag_devil", "enabled",   first ? 1 : g_fdOn, ini) != 0;
    LONG flag  = (LONG)GetPrivateProfileIntA("flag_devil", "flag_max",  first ? 4 : g_fdFlag, ini);
    LONG devil = (LONG)GetPrivateProfileIntA("flag_devil", "devil_max", first ? 4 : g_fdDevil, ini);
    LONG jobm  = (LONG)GetPrivateProfileIntA("flag_devil", "job_max",   first ? 4 : g_fdJob, ini);
    LONG each  = (LONG)GetPrivateProfileIntA("flag_devil", "log_each",  first ? 0 : g_fdLogEach, ini) != 0;
    LONG job8  = (LONG)GetPrivateProfileIntA("flag_devil", "job_flag_devil_stones", first ? 0 : g_fdJob8, ini) != 0;
    InterlockedExchange(&g_fdJob8, job8);
    Log("Flag/Devil blues: job_flag_devil_stones=%ld (%s)", job8,
        job8 ? "the 8 Flag/Devil stones also work on job suits" : "job suits take only the Job STR/INT stones");
    if (flag < 0 || flag > 12)   { Log("Flag/Devil blues: ignored flag_max=%ld (allowed 0..12)", flag);   flag = g_fdFlag; }
    if (devil < 0 || devil > 12) { Log("Flag/Devil blues: ignored devil_max=%ld (allowed 0..12)", devil); devil = g_fdDevil; }
    if (jobm < 0 || jobm > 12)   { Log("Flag/Devil blues: ignored job_max=%ld (allowed 0..12)", jobm);    jobm = g_fdJob; }
    InterlockedExchange(&g_fdOn, on);
    InterlockedExchange(&g_fdFlag, flag);
    InterlockedExchange(&g_fdDevil, devil);
    InterlockedExchange(&g_fdJob, jobm);
    InterlockedExchange(&g_fdLogEach, each);
    Log("Flag/Devil blues: enabled=%ld flag_max=%ld devil_max=%ld job_max=%ld log_each=%ld", on, flag, devil, jobm, each);
}

// ---- v7.1: Gemini stones on job suits (3/1/7/x) with the normal magic stone request (0x7151 type 4)
// v7.0 sent job suits as type 18 (CEnchant_TradeEquipMagicStone), but that path is for the newer ITEM_TRADE_* gear
// (3/4/x) and "magic runes" (3/3/11/13): its slot check 0x5F2CF0/0x5F2970 refuses 3/1/7 suits and our 3/3/11/1 stones.
// Type 4 refuses job suits in two places:
//   0x5E96F2 request reader 0x5E96C0 (target item): item vfunc +0x4DC (0x542760 = "is 3/1/7") -> 0x5408
//            "Items that are not equipments can not be reinforced." We let it through for type 4 only.
//   0x5EF7EB _BlessItem: stone level ([stone ref+0x2A0], 1 for Gemini) must equal the item's degree
//            ((ItemClass-1)/3+1; EU job suits of class 5/7 are degree 2/3) -> 0x540F. Skipped for Gemini stones.
// Only the 8 Gemini stones have a blue in the trader/hunter/thief groups, so no other stone can land on a suit.

// 0 = not Gemini, 1 = one of the 8 Flag/Devil Gemini stones, 2 = a Gemini job stone (MATTR_GEMINI_JOB_*)
static int FdGeminiName(const BYTE* str)   // MSVC std::string: buffer +4 (SSO 16), capacity +0x18
{
    __try {
        const char* t = *(DWORD*)(str + 0x18) >= 16 ? *(const char**)(str + 4) : (const char*)(str + 4);
        if (!t || strncmp(t, "MATTR_GEMINI_", 13) != 0) return 0;
        return strncmp(t + 13, "JOB_", 4) == 0 ? 2 : 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

static volatile LONG g_fdJob8Refused = 0;     // counter for the log

// _BlessItem at 0x5EF7EB: ebx = the stone slot (item at +4; its ref Desc1 std::string at ref+0x2A4), esi = the
// target item. 0 = the game's degree rule, 1 = Gemini stone: rule skipped, 2 = refuse (0x540F).
// v7.3: the 8 Flag/Devil Gemini stones are refused on job suits unless [flag_devil] job_flag_devil_stones=1.
static int __cdecl FdBlessCheck(BYTE* slot, BYTE* item)
{
    if (!g_fdOn) return 0;
    int g = 0;
    __try {
        BYTE* stone = *(BYTE**)(slot + 4);
        BYTE* data = stone ? *(BYTE**)(stone + 0x34) : nullptr;
        BYTE* ref = data ? *(BYTE**)(data + 0x18) : nullptr;
        g = ref ? FdGeminiName(ref + 0x2A4) : 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    if (!g) return 0;
    if (g == 1 && !g_fdJob8 && FdJobLevel(item) >= 0) {
        if (g_fdLogEach || InterlockedIncrement(&g_fdJob8Refused) <= 3)
            Log("Flag/Devil blues: Flag/Devil Gemini stone refused on a job suit (job_flag_devil_stones=0)");
        return 2;
    }
    if (g_fdLogEach) Log("Flag/Devil blues: Gemini stone: item degree rule skipped");
    return 1;
}

static volatile LONG g_fdJobAllowed = 0;     // counter for the log

static const DWORD kFdJobReqAt = 0x005E96F2;      // FF D0 83 F8 01 74 E7  call eax / cmp eax,1 / je 0x5E96E0
static const DWORD kFdJobReqRefuse = 0x005E96E0, kFdJobReqBack = 0x005E96F9;
static const DWORD kFdDegreeAt = 0x005EF7EB;      // 3B C7 0F 85 8E 00 00 00  cmp eax,edi / jne 0x5EF881
static const DWORD kFdDegreeOk = 0x005EF7F3, kFdDegreeBad = 0x005EF881;

static void __cdecl FdJobReqLog()
{
    if (g_fdLogEach || InterlockedIncrement(&g_fdJobAllowed) <= 3)
        Log("Flag/Devil blues: job suit accepted for a magic stone (request type 4)");
}

// In 0x5E96C0 after push esi: [esp+8] item, [esp+0xC] request type (byte).
__declspec(naked) static void FdJobReqHook()
{
    __asm {
        call eax                    // item vfunc +0x4DC: 1 = job suit
        cmp eax, 1
        jne back
        cmp dword ptr [g_fdOn], 0
        je refuse
        cmp dword ptr [g_fdJob], 0
        je refuse
        cmp byte ptr [esp + 0x0C], 4
        jne refuse
        pushad
        call FdJobReqLog
        popad
    back:
        jmp dword ptr [kFdJobReqBack]
    refuse:
        jmp dword ptr [kFdJobReqRefuse]
    }
}

__declspec(naked) static void FdDegreeHook()
{
    __asm {
        pushad
        push esi                    // target item
        push ebx                    // stone slot
        call FdBlessCheck
        add esp, 8
        cmp eax, 1
        popad                       // keeps the flags
        je ok                       // 1: Gemini stone, degree rule skipped
        ja bad                      // 2: refused
        cmp eax, edi                // 0: the game's rule
        je ok
    bad:
        jmp dword ptr [kFdDegreeBad]
    ok:
        jmp dword ptr [kFdDegreeOk]
    }
}

static bool FdJmpPatch(DWORD at, const BYTE* want, int n, void* to, const char* what)
{
    BYTE* p = (BYTE*)at;
    __try {
        if (memcmp(p, want, n) != 0) {
            Log("Flag/Devil blues: %s NOT installed: 0x%08X is %02X %02X %02X (wrong exe or another hook)", what, at, p[0], p[1], p[2]);
            return false;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("Flag/Devil blues: %s NOT installed: not readable", what); return false; }
    DWORD old;
    if (!VirtualProtect(p, n, PAGE_EXECUTE_READWRITE, &old)) { Log("Flag/Devil blues: VirtualProtect failed at 0x%08X", at); return false; }
    p[0] = 0xE9;
    *(DWORD*)(p + 1) = (DWORD)to - (at + 5);
    for (int i = 5; i < n; i++) p[i] = 0x90;
    VirtualProtect(p, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, n);
    return true;
}

static void InstallFdJobSuits()
{
    static const BYTE req[7] = { 0xFF, 0xD0, 0x83, 0xF8, 0x01, 0x74, 0xE7 };
    static const BYTE deg[8] = { 0x3B, 0xC7, 0x0F, 0x85, 0x8E, 0x00, 0x00, 0x00 };
    bool a = FdJmpPatch(kFdJobReqAt, req, 7, (void*)&FdJobReqHook, "job suit request");
    bool b = FdJmpPatch(kFdDegreeAt, deg, 8, (void*)&FdDegreeHook, "Gemini degree rule");
    Log("Flag/Devil blues: job suits (type 4): request %s, Gemini degree rule %s",
        a ? "hooked" : "NOT hooked", b ? "hooked" : "NOT hooked");
}

static void InstallFlagDevil()
{
    BYTE* p[2];
    __try {
        for (int i = 0; i < 2; i++) {
            p[i] = (BYTE*)kFdCalls[i];
            DWORD to = kFdCalls[i] + 5 + *(DWORD*)(p[i] + 1);
            if (p[i][0] != 0xE8 || to != kFdMaxFn) {
                Log("Flag/Devil blues NOT installed: 0x%08X is not call 0x%08X (wrong exe or another hook)", kFdCalls[i], kFdMaxFn);
                return;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("Flag/Devil blues NOT installed: address not readable"); return; }
    for (int i = 0; i < 2; i++) {
        DWORD rel = (DWORD)&FdMaxHook - (kFdCalls[i] + 5), old;
        if (!VirtualProtect(p[i] + 1, 4, PAGE_EXECUTE_READWRITE, &old)) { Log("Flag/Devil blues: VirtualProtect failed at 0x%08X", kFdCalls[i]); return; }
        *(DWORD*)(p[i] + 1) = rel;
        VirtualProtect(p[i] + 1, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p[i], 5);
    }
    Log("Flag/Devil blues: magic stone limit hooked (2 calls in _BlessItem 0x5EF620)");
    InstallFdRoll();
    InstallFdJobSuits();
}
