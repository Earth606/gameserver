// Unique zerk: uniques give no berserk (zerk) points to the player who kills them. Included by GsSilk.cpp.
//
// How zerk from kills works in SR_GameServer (image base 0x480000):
//   - when a monster dies, 0x6BD550 walks its attacker list. For the attacker marked as the killer it calls the
//     zerk formula 0x493F00 thiscall(formula, killer, monster, int* points) -> chance out of 10000, then
//     rand() % 10000 < chance gives `points` zerk to the killer (0x5B5660) or shares it with the party (0x6E7410).
//   - the formula starts with points = 1 and a chance from the level difference, then switches on the monster's
//     rarity (vf+0x130) through the table at 0x494068:
//       rarity 3 (unique) and 8 (unique 2) -> 0x494017: points = 5, chance = 20000  (full zerk, always)
//       rarity 4 -> chance x5, rarity 6 -> chance x2, rarity 5/7 and normal monsters -> unchanged
//   - 0x494017: 85 ED  74 07  C7 45 00 05 00 00 00  BF 20 4E 00 00   (test ebp,ebp / je / mov [ebp],5 / mov edi,20000)
// The DLL writes 31 FF EB 0C there (xor edi,edi / jmp 0x494027): for rarity 3 and 8 the chance becomes 0, so the
// roll never passes and no zerk is given (also not to the party). Every other rarity takes its normal path.
// [unique] no_zerk=0 in GS_silk.ini puts the original 4 bytes back (read live, like the other settings).

static const DWORD kZerkAt    = 0x00494017;
static const DWORD kZerkTable = 0x00494068;   // 6 entries, rarity 3..8
static const BYTE  kZerkOrig[4]  = { 0x85, 0xED, 0x74, 0x07 };
static const BYTE  kZerkPatch[4] = { 0x31, 0xFF, 0xEB, 0x0C };
static const BYTE  kZerkRest[12] = { 0xC7, 0x45, 0x00, 0x05, 0x00, 0x00, 0x00, 0xBF, 0x20, 0x4E, 0x00, 0x00 };
static bool g_zerkOk = false;          // the bytes are where we expect them (checked once)
static volatile LONG g_zerkOn = -1;    // -1 = not applied yet
static volatile LONG g_zerkWanted = 1; // from GS_silk.ini at start-up

static bool ZerkCheck()
{
    BYTE* p = (BYTE*)kZerkAt;
    const DWORD* table = (const DWORD*)kZerkTable;
    bool head = memcmp(p, kZerkOrig, 4) == 0 || memcmp(p, kZerkPatch, 4) == 0;
    bool rest = memcmp(p + 4, kZerkRest, sizeof(kZerkRest)) == 0;
    bool tab  = table[0] == kZerkAt && table[5] == kZerkAt;      // rarity 3 and 8 use this branch
    if (!(head && rest && tab)) {
        Log("Unique zerk switch NOT installed: unexpected bytes at 0x%08X (head %d, rest %d, table %d)", kZerkAt, head, rest, tab);
        return false;
    }
    return true;
}

static void ZerkApply(LONG on)
{
    if (!g_zerkOk || on == g_zerkOn) return;
    BYTE* p = (BYTE*)kZerkAt;
    DWORD old;
    if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) { Log("Unique zerk switch: VirtualProtect failed"); return; }
    memcpy(p, on ? kZerkPatch : kZerkOrig, 4);   // both 2+2-byte instructions start at the same offsets
    VirtualProtect(p, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 4);
    InterlockedExchange(&g_zerkOn, on);
    Log("Unique zerk: %s", on ? "uniques (rarity 3/8) give NO zerk on the last hit" : "original (uniques give full zerk)");
}

static void ZerkLoadSettings(const char* ini, bool first)
{
    LONG v = (LONG)GetPrivateProfileIntA("unique", "no_zerk", first ? 1 : (g_zerkOn == 1 ? 1 : 0), ini) != 0;
    if (!first) ZerkApply(v);          // at start-up InstallUniqueZerk applies it
    else InterlockedExchange(&g_zerkWanted, v);
}

static void InstallUniqueZerk()
{
    g_zerkOk = ZerkCheck();
    if (g_zerkOk) ZerkApply(g_zerkWanted);
}
