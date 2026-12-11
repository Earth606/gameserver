# CTF + Battle Arena teams: the GameServer reads them, SQL does the rest (DLL v4)

v1/v2 of this DLL moved rejoining players to their base themselves. v1 kept moving them again and again.
**Since v3 it doesn't move anybody.** It only reads each player's team from the game and writes it to SQL.
Our SQL rejoin (`..\1_install_arena_ctf_rejoin.sql`) then sends a rejoining player to their own team's spot
from `_x_BaCtfRejoinBase`.

| File | MD5 |
|---|---|
| `dbghelp.dll` (v5.4: v5.3 without the CTF End hook) | `EB206294B752EE43C8E180A8EE8EA80E` |
| `dbghelp_v5.3.dll` (v5.3: v5.2 + unique notice filter, see `..\..\unique_notice_filter`) | `CBC7E89C5156C0171F363985854DBE88` |

## v5.4 (2026-12-10): CTF End hook removed

The live memory check showed that Vanguard's `GameServer.dll` loads after our DLL and puts its own handler
(`0x10056A00`) in the CTF End vtable entry `0x00DF4034`. That handler calls the game's End (`0x7DD6F0`) directly,
so our hook in that entry never ran ("CTF schedule ended" never appeared in any log). v5.4 no longer touches that
entry. Nothing else changed. `_x_CtfTeam` is still emptied at CTF end by the SQL side
(`_GameServerOnFlagWorldFinish`), and rows older than 2 hours are ignored anyway.

After install the log shows `CTF team installed (v5.4, ...); CTF end left to Vanguard + SQL`.
Every other patch of ours sits on a spot Vanguard doesn't touch (checked on GS1-GS4).
| `dbghelp_v5.2.dll` (v5.2: the game's own arena entry counts for one Enter only) | `3976453F68822D76562C7328312D8E83` |
| `dbghelp_v5.1.dll` (v5.1: like v5, and a relog is seen by the new character object) | `FD5F3A18B85B0BF13CCC3CF750300A20` |

## Battle Arena switched off (2026-12-09)

The Battle Arena rejoin is dropped: the relog came back on the right team but without the arena suit, and the
suit could not be traced. Put this in `GS_silk.ini` on every GameServer (read live, no restart):

```
[rejoin]
ba=0
```

The arena hooks stay installed and just do nothing. CTF (`ctf=1`) and silk are not touched. The SQL side is
`..\8_disable_battle_arena_rejoin.sql`.

## v5.2 (2026-12-08)

v5.1 test: the arena started 19:40:45 and Earth05 was back inside at 19:41:13, only 28 s later. v5.1 took
every Enter within 30 s of the game's own arena entry as that entry, so it skipped the relog without a word.
v5.2 uses the game's own entry for the first Enter after it only, and logs it (`... through the game's own entry`).
| `dbghelp_v5.dll` (v5: silk + CTF + Battle Arena teams + arena rejoin back into the match) | `99EA76824CD6D9DFA242CAAA4E639793` |

## v5.1 (2026-12-08)

v5 test: the relog sent Earth05 back to the team A gate (Vanguard), but no suit, and no "Arena rejoin" log line.
v5 only treated an entry as "came back" when the world key changed across Enter; on a relog it is already the
arena before Enter, so v5 took it for a respawn and did nothing. v5.1 also treats it as a comeback when the
character object is a new one (a relog makes a new object; a respawn keeps the same one), and logs every arena
entry it does not handle (`Arena enter: ...`), so a test always shows what it saw.
| `dbghelp_ROLLBACK_v4_7CC0B42F.dll` (silk only, without any CTF part) | `7CC0B42F803614C4EC845B1531508B4F` |

The silk code is unchanged.

## v5 (2026-12-08): Battle Arena rejoin brings you back INTO the match
Test of 18:20: after the rejoin you were in the arena, but with no suit and not on a team. The rejoin is a
Vanguard teleport, and the game's own arena entry does more than teleport. Its ShardManager message
(handler `0x7C8810`) does three things:
1. teleport to the team gate (`0x7C8750`);
2. add the player to the arena's team list (`0x7B7E60`);
3. send the arena event `0xEF` (`0x521B70`). Correction (2026-12-09): this event only goes to the game's
   log system; it doesn't dress anybody. Where the suit comes from is still open (not Vanguard).

v5 notes every player the game brings in itself (step 1). When a player enters an arena world any other way
(the rejoin teleport), it does steps 2 and 3 for them, with the team they had in that arena. It never does
this for monsters, for normal entries, or for moves inside the arena (respawn). `GS_silk.log` shows
`Arena rejoin: key … back in the match as team A/B`.

The team comes from the game's own list, or from what the DLL saw when the player first entered that arena
(last 30 minutes). So the DLL has to be running when the arena starts.

Switches in `GS_silk.ini` (live): `[rejoin] ba_join=0` turns off only this part; `ba=0` turns off the whole
arena part.

Also fixed in the SQL (`..\1_install` and `..\7_install`): Vanguard's arena team list holds the account JID
in its `CharID` column, so the old lookup never matched. Re-run `7_install_ba_team_table.sql`.

Test (Score 8 or Occupy 8 is best):
1. Join with two players, one per team. Check the point monsters spawn before anyone disconnects.
2. Disconnect one, log in, press Yes. You should be back with the arena suit, on your team; kills and points
   count. `GS_silk.log`: `Arena rejoin: key … back in the match as team …`.
3. Check the point monsters again after the rejoin.

## v4 (2026-12-08): Battle Arena
The same thing for Battle Arena (worlds 42-50), in its own table `_x_BaTeam`:
- **Team:** when a player enters an arena world, the DLL reads their team with the same lookup the arena's own
  respawn uses before it picks the A or B gate (0 = A, 1 = B). Players only; monsters are never asked.
  The team is set at sign-up, so it is read right at entry. A respawn enters again and re-reads it.
- **Table:** `_x_BaTeam_Set` writes it and sets the player's team in our rejoin tables.
  `_x_BaCtfRejoin_FindTeam` reads `_x_BaTeam` first. This fixes Occupy 8, Score 8 and Score 16, where
  both gates are in one region and the old way could only guess.
- **End:** when a Battle Arena ends (the game's arena End, in all 7 arena kinds: schedule, random, party,
  guild, job, job war, event ghost), the DLL calls `_x_BaTeam_Clear`. The table is emptied.
- **Spots:** unchanged. The table already has the game's own A / B gates, where the arena puts you on entry
  and on respawn.
- **Switch:** `[rejoin] ba=0` in `GS_silk.ini` turns the arena part off (live); `ctf=0` still turns CTF off.

Install: run `..\7_install_ba_team_table.sql`, then put this `dbghelp.dll` on the GameServers.
`GS_silk.log` should show `Arena team installed (v4, ...)` with `7 of 7 schedule entries`, and the CTF line
`CTF team installed (v4, ...)`.

Test: start a Battle Arena with players on both sides, ideally Occupy 8 or Score 8 / 16.
1. `GS_silk.log` shows `Arena team: CharID … is team A/B - written to _x_BaTeam` for each player.
2. `..\3_check.sql` part 4c lists both teams.
3. Disconnect one player, log back in, press Yes: they land at their own gate, and the rejoin log says
   `Yes -> team A` or `team B`, not `team ?`.
4. When the arena ends, `GS_silk.log` shows `Arena team: Battle Arena ended - _x_BaTeam emptied`.

## v3.1 (2026-12-08)
- **No more `## Illegal ## IGObj::GetJID` / `WriteDump` in the GameServer log.** v3 asked every object that
  entered CTF for its player key, monsters included. On a monster, the game logs that call as illegal and
  writes a dump file (23 small ones in `GS2\Dump\2026-12-08`, safe to delete). v3.1 asks players only.
- **The table is emptied when CTF ends.** The match ends on its schedule (`SCHEDULE_DEF_FLAG_WORLD End()`),
  without Vanguard's WIN/LOSE/DRAW call. v3.1 hooks the game's CTF end and calls `_x_CtfTeam_Clear`.
  Run `..\6_ctf_end_clear_grant.sql` once, so the DLL's login may call it.
  `GS_silk.log` then shows `CTF team: CTF ended - _x_CtfTeam emptied`.

## How it works
1. A player comes into the CTF world (29): at match start, on a respawn, or through the rejoin box.
2. About 2 seconds later, the DLL asks the game for that player's team, using the same call the game uses for
   its own respawns. Team 0 (red) = our team **A**, team 1 (blue) = our team **B**.
3. The DLL calls `SILKROAD_R_EVENTS.dbo._x_CtfTeam_Set CharID, team`. That proc:
   - keeps one row per player in `_x_CtfTeam`, which lists both teams of the running CTF;
   - sets the player's team in our rejoin tables, so their base is right even if the first spawn guessed
     wrong.
4. On a rejoin, `_x_BaCtfRejoin_FindTeam` reads `_x_CtfTeam` first, so the Yes in the box sends you to your
   own team's spot.
5. When CTF ends, the DLL (and also Vanguard's `_GameServerOnFlagWorldFinish`, if a result is sent) empties `_x_CtfTeam` (TRUNCATE) and our CTF rejoin rows. The next match starts clean.

A player without a team (a GM looking around) is never written. Every call into the game is guarded, and a
failed SQL call is only logged; the game goes on either way.

## Install (you, on the server)
1. **SQL:** run `..\4_install_ctf_team_table.sql` in SSMS. It needs `1_install_arena_ctf_rejoin.sql` already
   installed, which it is. It:
   - creates `_x_CtfTeam` and the procs `_x_CtfTeam_Set` and `_x_CtfTeam_Clear`;
   - updates `_x_BaCtfRejoin_FindTeam`;
   - adds the finish hook to `VanGuard.dbo._GameServerOnFlagWorldFinish`;
   - gives the DLL's SQL login (`gs_silk_reader`) EXECUTE on `_x_CtfTeam_Set` only.

   It does not touch your team spots in `_x_BaCtfRejoinBase`.
2. **GameServer:** stop it, replace `dbghelp.dll` with the v3.1 one (on each GameServer that can host CTF), and
   start it again. `[rejoin] ctf=` in `GS_silk.ini` still works: `ctf=0` stops the team writing, live.
3. `GS_silk.log` should show `CTF team installed (v3.1, ...)` with `CTF end (0x00DF4034)` and no `NOT hooked`.

## Test
1. Start CTF with players on both teams. In `GS_silk.log`, every player should get one line like
   `CTF team: CharID 17 is team 0 (red) - written to _x_CtfTeam`.
2. `..\3_check.sql`, part 4b, lists both teams with names. Check them against what you see in game.
3. Disconnect a blue player, log back in, press Yes. They should land at team B's spot, and the log should
   show `Yes -> team B`.
4. When the match ends, `_x_CtfTeam` should be empty, and the log should show `CTF ended: team table emptied`.

If step 1 shows `SQL CTF team write failed` with a permission error, step 1 of Install wasn't run on the
same SQL server as the DLL's `[sql] conn`.

Undo: `..\2_rollback_arena_ctf_rejoin.sql` removes everything, including the finish hook. For the DLL alone,
put `dbghelp_ROLLBACK_v4_7CC0B42F.dll` back as `dbghelp.dll`.
