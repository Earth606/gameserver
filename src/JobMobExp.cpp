// Job EXP from monsters: hunters and thieves get no job EXP for killing monsters. Included by GsSilk.cpp.
//
// How it works in SR_GameServer (image base 0x480000):
//   - the "EXP from a killed monster" code of CGObjPC (ends at 0x5BD66B) gives the normal EXP first
//     (0x5BD590 / 0x5BD566) and then asks 0x810780 thiscall(job manager = pc + 0x2678):
//       0x5BD598  call 0x810780 / test eax,eax / je 0x5BD610
//     0x810780 = 1 for job 1 (hunter) and job 2 (thief), 0 for 0 (none), 3 (trader) and 0xFF.
//   - when it is 1, the monster's EXP (scaled by the server's EXP and job EXP rates) is also given as job EXP:
//       0x5BD5FD  pc->vf+0x3A8 (0x5CA570) -> 0x810E80 CGObjPC_TradeConflictManager::GainExperience
// So one level 100 monster could give a thief millions of job EXP, while a sale gives a fixed amount from SQL
// (VanGuard.._x_JobPay). That was the "random" thief level.
// The DLL points that one call (only that) at JobMobHook: it answers 0 for a job that is switched off.
// Normal EXP/SP, sales, quests and items are not changed, and the other callers of 0x810780 keep the original.
//
// dbghelp.ini: [job] monster_exp_hunter / monster_exp_thief: 0 = no job EXP from monsters, 1 = original game.
// v7.6: a missing line now means 1 (original), and with both 1 at GameServer start nothing is hooked at all.
// Vanguard has its own switch for the same thing (_SharedContentConfig DISABLE_JOB_EXP_MOBS), so this is not needed.

static const DWORD kJobMobCall = 0x005BD598;
static const DWORD kJobMobFn   = 0x00810780;
static const DWORD kJobTypeFn  = 0x00810760;     // thiscall(manager) -> al: job type, 0xFF without owner
static const BYTE  kJobMobRest[4] = { 0x85, 0xC0, 0x74, 0x6F };   // test eax,eax / je 0x5BD610
static volatile LONG g_jobMobHunter = 1, g_jobMobThief = 1;
static bool g_jobMobHooked = false;

// Called like 0x810780: thiscall without stack arguments, result in EAX.
static int __fastcall JobMobHook(void* mgr, void*)
{
    BYTE job = ((BYTE(__fastcall*)(void*, void*))kJobTypeFn)(mgr, nullptr);
    if (job == 1) return g_jobMobHunter != 0;
    if (job == 2) return g_jobMobThief != 0;
    return job != 0 && job != 3 && job != 0xFF;     // same as the original for anything else
}

static void JobMobLoadSettings(const char* ini, bool first)
{
    LONG h = (LONG)GetPrivateProfileIntA("job", "monster_exp_hunter", first ? 1 : g_jobMobHunter, ini) != 0;
    LONG t = (LONG)GetPrivateProfileIntA("job", "monster_exp_thief",  first ? 1 : g_jobMobThief,  ini) != 0;
    InterlockedExchange(&g_jobMobHunter, h);
    InterlockedExchange(&g_jobMobThief, t);
    Log("Job EXP from monsters: hunter=%ld thief=%ld (0 = none, 1 = original)%s", h, t,
        !first && !g_jobMobHooked && !(h && t) ? " - needs a GameServer restart" : "");
}

static void InstallJobMobExp()
{
    if (g_jobMobHunter && g_jobMobThief) { Log("Job EXP from monsters: original game, not hooked"); return; }
    BYTE* p = (BYTE*)kJobMobCall;
    __try {
        DWORD to = kJobMobCall + 5 + *(DWORD*)(p + 1);
        if (p[0] != 0xE8 || to != kJobMobFn || memcmp(p + 5, kJobMobRest, 4) != 0) {
            Log("Job EXP from monsters NOT installed: 0x%08X is not call 0x%08X (wrong exe or another hook)", kJobMobCall, kJobMobFn);
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("Job EXP from monsters NOT installed: address not readable"); return; }
    DWORD old;
    if (!VirtualProtect(p + 1, 4, PAGE_EXECUTE_READWRITE, &old)) { Log("Job EXP from monsters NOT installed: VirtualProtect failed"); return; }
    *(DWORD*)(p + 1) = (DWORD)&JobMobHook - (kJobMobCall + 5);
    VirtualProtect(p + 1, 4, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
    g_jobMobHooked = true;
    Log("Job EXP from monsters: hooked (call at 0x%08X)", kJobMobCall);
}
