# Job EXP balance: level 40 = 600 paid trades (10 a day x 60 days) - 2026-12-24

> v7.6: a missing `[job]` line now means 1 (original game), and with both at 1 nothing is hooked. Vanguard has its own switch
> for this (`_SharedContentConfig` `DISABLE_JOB_EXP_MOBS`), so the DLL part is not needed.

| Part | What it does |
|---|---|
| `1_job_exp_balance.sql` | New EXP for job levels 1-39 (total 855,371). Trader, hunter and thief: 1,426 EXP per sale (was 250), first 10 sales a day per character. Characters below level 40 keep level and %. |
| `2_rollback.sql` | Undo |
| `gameserver_dll\dbghelp.dll` + `dbghelp.ini` | v7.4 = v7.3 + `[job]`: no job EXP for killing monsters (hunter and thief) |
| `client\server_dep\silkroad\textdata\tradeconflict_joblevel.txt` | Media.pk2, same path: the same EXP table for the client |

## Why thief EXP was random
SR_GameServer 0x5BD598 gives hunters and thieves (not traders) job EXP for every monster they kill in the job suit. The sale itself is a fixed amount.

## Install (all together)
1. Close all GameServers and the ShardManager.
2. Run `1_job_exp_balance.sql` (nothing highlighted, F5).
3. Copy both files of `gameserver_dll\` into GS1, GS2, GS3 and GS4.
4. Pack the client file.
5. Start the servers. `GS_silk.log` must show `Job EXP from monsters: hooked`.

Other numbers: `@ExpPerSale` and `@SalesPerDay` at the top of script 1, before running it.

## Tested
SQL on tempdb copies (apply, second run refused, 12 sales = 10 paid, undo identical). DLL hook on the real SR_GameServer code for all job types and ini settings. Not tested in game.
