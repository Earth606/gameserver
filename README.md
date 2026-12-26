# GameServer DLL (dbghelp.dll proxy for SR_GameServer.exe)

Loaded by SR_GameServer.exe as `dbghelp.dll` (calls forwarded to the system dbghelp, see `src/forwards.h`).
Current version: **v7.6**.

| File | What it does |
|---|---|
| `src/GsSilk.cpp` | Gift silk: NPC items with PaymentDevice 4 are paid from `SK_Silk.silk_gift` (hook in the price check at 0x75C384); old Item Mall 0x35F7 sender at 0x614DE0 (`[silk] mall=`) |
| `src/ArenaRejoin.cpp` | CTF / Battle Arena team tables + Battle Arena rejoin (vtable hooks on Enter / CTF timer / BA End) |
| `src/UniqueNotice.cpp` | Unique spawn/kill notice filter from `SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice` |
| `src/UniqueZerk.cpp` | Uniques (rarity 3/8) give no zerk on the last hit, always on (docs/unique_zerk.md) |
| `src/FlagDevilBlues.cpp` | Magic stones: max blues on Flags (13/4) and Devil attaches (13/3), `[flag_devil] flag_max= / devil_max=` (docs/flag_devil_blues.md) |
| `src/CtfKey.cpp` | Capture the Flag: the key can only be taken from close by (`[ctf] key_radius=3`), docs/ctf_key.md |
| `src/JobMobExp.cpp` | Job EXP from monsters off for hunters / thieves (`[job]`), off by default since v7.6, docs/job_exp_monsters.md |
| `src/DungeonSight.cpp` | Listed dungeon regions see whole dof blocks like 0x8001 (`[dungeon_sight] regions=`, range `cell=`, docs/dungeon_sight.md) |
| `test/` | hooktest / loadtest helpers, zerktest (zt.bat), sighttest (st.bat), old-ini fallback (fb.bat), CTF key (ck.bat) |

Build: `build.bat` (VS 2022 Build Tools, x86) -> `bin\dbghelp.dll`.
Settings: `dbghelp.ini` next to the exe (read live; `release/dbghelp.ini` is a template, the real one holds the SQL connection).
Log: `GS_silk.log`.

## Vanguard (GameServer.dll) compatibility, checked 2026-12-10

Live memory of GS1-GS4 compared with the exe on disk: none of our patches overlaps a Vanguard patch,
and Vanguard doesn't patch any game function we call. v5.4 dropped the CTF End hook (vtable 0x00DF4034):
Vanguard replaces that entry after us and calls the game's End directly, so it never ran.

More notes in `docs/`.

## Release

`release/dbghelp.dll` = v7.6, MD5 `91EF84D4AF97A32B59D11C0AF9B885B0` (CTF key; offline tests only, not yet confirmed in game).
v6.4 added `[pity]`: Wheel of Fortune pity counter for 11-line chests by ItemDBID, see docs/wheel_rates.md.
`release/dbghelp.ini` = the ONE settings file, every key with comments (set `conn=` to your read-only SQL login; the real one is never in this repo).
Copy both next to SR_GameServer.exe (GS1-GS4), remove the old `GS_silk.ini`, and restart. v5.8 reads `dbghelp.ini`; without it, it falls back to an old `GS_silk.ini` and logs `(old name: rename it to dbghelp.ini)`.
The log then shows `CTF team installed (v5.4, ...); CTF end left to Vanguard + SQL`.

## DungeonSight add-on (separate DLL)

`dungeon_sight/` = a separate small `dbghelp.dll` that only gives open dungeons (C9 arena, region -32733) whole-map sight like West_China (0x8001). It loads the existing GsSilk DLL renamed `dbghelp_gssilk.dll`, so GsSilk itself is not changed. Explanation, install and tests: `dungeon_sight/README.md`.
