# GameServer DLL (dbghelp.dll proxy for SR_GameServer.exe)

Loaded by SR_GameServer.exe as `dbghelp.dll` (calls forwarded to the system dbghelp, see `src/forwards.h`).
Current version: **v5.7**.

| File | What it does |
|---|---|
| `src/GsSilk.cpp` | Gift silk: NPC items with PaymentDevice 4 are paid from `SK_Silk.silk_gift` (hook in the price check at 0x75C384); old Item Mall 0x35F7 sender at 0x614DE0 (`[silk] mall=`) |
| `src/ArenaRejoin.cpp` | CTF / Battle Arena team tables + Battle Arena rejoin (vtable hooks on Enter / CTF timer / BA End) |
| `src/UniqueNotice.cpp` | Unique spawn/kill notice filter from `SILKROAD_R_EVENTS.dbo._x_UniqueNoNotice` |
| `src/UniqueZerk.cpp` | Uniques (rarity 3/8) give no zerk on the last hit, always on (docs/unique_zerk.md) |
| `src/DungeonSight.cpp` | Listed dungeon regions see whole dof blocks like 0x8001 (`[dungeon_sight] regions=`, docs/dungeon_sight.md) |
| `test/` | hooktest / loadtest helpers, zerktest (zt.bat), sighttest (st.bat) |

Build: `build.bat` (VS 2022 Build Tools, x86) -> `bin\dbghelp.dll`.
Settings: `GS_silk.ini` next to the exe (read live; not in this repo, it holds the SQL connection).
Log: `GS_silk.log`.

## Vanguard (GameServer.dll) compatibility, checked 2026-12-10

Live memory of GS1-GS4 compared with the exe on disk: none of our patches overlaps a Vanguard patch,
and Vanguard doesn't patch any game function we call. v5.4 dropped the CTF End hook (vtable 0x00DF4034):
Vanguard replaces that entry after us and calls the game's End directly, so it never ran.

More notes in `docs/`.

## Release

`release/dbghelp.dll` = v5.7 (v5.4 + uniques always give no zerk + dungeon sight `[dungeon_sight] regions=`, see docs/unique_zerk.md and docs/dungeon_sight.md), MD5 `51FE31FF3E3567CC07A837C7DCE515AA`. Copy it next to SR_GameServer.exe (GS1-GS4) and restart.
The log then shows `CTF team installed (v5.4, ...); CTF end left to Vanguard + SQL`.

## DungeonSight add-on (separate DLL)

`dungeon_sight/` = a separate small `dbghelp.dll` that only gives open dungeons (C9 arena, region -32733) whole-map sight like West_China (0x8001). It loads the existing GsSilk DLL renamed `dbghelp_gssilk.dll`, so GsSilk itself is not changed. Explanation, install and tests: `dungeon_sight/README.md`.
