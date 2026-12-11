# Unique notice filter (hide "appeared" / "killed" for chosen uniques)

| File | What |
|---|---|
| `1_install_unique_no_notice.sql` | table `SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice` + list proc + grant to `gs_silk_reader` |
| `2_rollback_unique_no_notice.sql` | removes them |
| `dbghelp.dll` (v5.4) | GameServer DLL: silk + CTF/arena teams + this filter; v5.4 drops the unused CTF End hook. MD5 `EB206294B752EE43C8E180A8EE8EA80E` |

Same DLL as `..\arena_ctf_rejoin\gameserver\dbghelp.dll`.

## Install
1. Run `1_install_unique_no_notice.sql`.
2. Stop GS1–GS4, copy `dbghelp.dll` into each GS folder, start them.
3. `GS_silk.log`: `Unique notice filter installed (v2, GS log lines kept)` and, within a minute, `Unique notice: N unique(s) with a hidden notice`.

## Use
```sql
INSERT INTO SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice (CodeName128, Note) VALUES ('MOB_xxx', N'why');   -- hide both
INSERT INTO SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice (CodeName128, HideSpawn, HideKill) VALUES ('MOB_xxx', 0, 1); -- only "killed"
DELETE FROM SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice WHERE CodeName128 = 'MOB_xxx';  -- show again
```
Changes are picked up within a minute, no restart. Each hidden notice logs `Unique notice hidden: RefObjID ...`.

## How it works (SR_GameServer)
- A monster with rarity 3 sends message 0x7808 to the ShardManager when it spawns (0x730170, only when the
  spawn call asks for a notice and the world is not an instance) or dies (0x58C490, killer known, not in an
  instance world): WORD 0x300C, WORD 0x0C05 appeared / 0x0C06 killed, DWORD RefObjID, ...
- Every GameServer gets it back; handler 0x4AC2F0 sends packet 0x300C to its players. Its only call is 0x4ADC80.
- The DLL replaces that call: for a listed RefObjID it skips the handler, everything else is unchanged.
