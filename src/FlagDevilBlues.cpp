// Flag / Devil blues: how many blues a magic stone may put on a Flag (avatar_extra, 3/1/13/4) or a
// Devil's Spirit (NASRUN, avatar_special_armlet, 3/1/14/1; until v6.6 this took the 13/3 avatar attach,
// which is not the Devil on this server). Included by GsSilk.cpp.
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
// The DLL points those two calls (only those) at FdMaxHook: Flags and Devils get [flag_devil] flag_max / devil_max,
// everything else gets the original value. Weapons, armour and other avatars are not changed.
// Packed TypeID: [[item+0x34]+0x18]+0x80: bits 4-9 TID1, 10-15 TID2, byte 2 TID3, byte 3 TID4.

static const DWORD kFdMaxFn    = 0x0054AC60;
static const DWORD kFdCalls[2] = { 0x005EF695, 0x005EFA59 };
static volatile LONG g_fdOn = 1, g_fdFlag = 4, g_fdDevil = 4;
static volatile LONG g_fdLogEach = 0;
static const DWORD kFdGeminiFirst = 595, kFdGeminiLast = 602;   // MATTR_GEMINI_* in _RefMagicOpt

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
    LONG cap = tid3 == 13 && tid4 == 4 ? g_fdFlag : tid3 == 14 && tid4 == 1 ? g_fdDevil : -1;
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

static void FdLoadSettings(const char* ini, bool first)
{
    LONG on    = (LONG)GetPrivateProfileIntA("flag_devil", "enabled",   first ? 1 : g_fdOn, ini) != 0;
    LONG flag  = (LONG)GetPrivateProfileIntA("flag_devil", "flag_max",  first ? 4 : g_fdFlag, ini);
    LONG devil = (LONG)GetPrivateProfileIntA("flag_devil", "devil_max", first ? 4 : g_fdDevil, ini);
    LONG each  = (LONG)GetPrivateProfileIntA("flag_devil", "log_each",  first ? 0 : g_fdLogEach, ini) != 0;
    if (flag < 0 || flag > 12)   { Log("Flag/Devil blues: ignored flag_max=%ld (allowed 0..12)", flag);   flag = g_fdFlag; }
    if (devil < 0 || devil > 12) { Log("Flag/Devil blues: ignored devil_max=%ld (allowed 0..12)", devil); devil = g_fdDevil; }
    InterlockedExchange(&g_fdOn, on);
    InterlockedExchange(&g_fdFlag, flag);
    InterlockedExchange(&g_fdDevil, devil);
    InterlockedExchange(&g_fdLogEach, each);
    Log("Flag/Devil blues: enabled=%ld flag_max=%ld devil_max=%ld log_each=%ld", on, flag, devil, each);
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
}
