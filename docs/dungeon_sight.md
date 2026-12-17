# Dungeon sight in GsSilk v5.7+

The same fix as the separate add-on in `dungeon_sight/` (full explanation there: `dungeon_sight/README.md`), built
into the main GsSilk DLL as `src/DungeonSight.cpp`.

- Open dungeons lost monsters after one step: in a dungeon SR_GameServer only lets you see the 3 x 3 cells of a 320-unit
  grid around you. Only region 0x8001 (West_China) uses whole dof blocks; v5.7+ makes those 5 checks
  (0xC5B900, 0xC5E216, 0xC5F3F8, 0xC5F606, 0xC60869) also accept the listed regions.
- Settings in `dbghelp.ini` (v5.8; `GS_silk.ini` before):

  ```ini
  [dungeon_sight]
  regions=-32733      ; comma list (signed or 0x8023). Missing key = -32733, empty = off
  ```
- Log line: `Dungeon sight: regions ... see whole dof blocks like 0x8001 (5 checks patched)`. Any byte mismatch: nothing patched.
- Test: `test/sighttest.cpp` / `st.bat` (copy of the live exe's code, not a live GameServer): ALL OK.

Use **either** v5.8 (`release/dbghelp.dll`, also brings the v5.4-v5.6 changes) **or** the add-on in front of the old
GsSilk DLL, not both.
