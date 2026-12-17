# DungeonSight add-on (dbghelp.dll) — far sight in open dungeons

A separate, small GameServer DLL. It does one thing: in the dungeon regions you list, players and monsters stay in sight
across the whole map instead of only 320–640 units around you. Made for the C9 Arena Stage (region **-32733**).
It is kept apart from the GsSilk DLL (`../src`, `../release`) on purpose, so the two never conflict: the add-on loads
whatever GsSilk build the GameServer already uses, unchanged.

## The problem

In the C9 arena a monster (the Dragon) disappeared after one step and came back one step later. Clicking it first and then
stepping away closes its HP bar, so it is the **GameServer** that despawns it, not the client drawing it.
Changing the dungeon's fog end in the `.dof` (1000 → 9000) changed nothing.

## What the GameServer does (SR_GameServer.exe, image base 0x480000)

Found by reverse engineering; all addresses are the same in GS1–GS8 (same exe).

- A dungeon region (vtable 0xDDB1D4) keeps one sight block per "block" of its `CRTNavMeshDungeon`. You see objects in your
  own block and its neighbour blocks.
- Normally those blocks are **cells of a 320 × 320 grid** the server lays over the `.dof` bounding box:
  - grid size, loader 0xC621C0: `nx = ceil(w / 320)`, `ny = ceil(h / 3,200,000)`, `nz = ceil(d / 320)` (constants 0xE3B378 / 0xE3B370);
  - position → cell, 0xC5F600: `(x − minX) / 320`, `(z − minZ) / 320` (constant 0xDC1230, which the open-world regions share);
  - neighbours, 0xC60830: the 3 × 3 cells around yours.

  So inside any dungeon you only see about 320–640 units. Joymax's dungeons are small walled rooms, so it never shows there.
  An open arena shows it at once.
- **One exception is hard-coded: region 0x8001 (-32767, West_China / Donwhang cave).** For that region the server skips the
  grid and uses whole `.dof` blocks (each placed `.bsr`) and their link lists. The region id is compared with 0x8001 in
  exactly five places:

  | Address | Instruction | Function |
  |---|---|---|
  | 0xC5B900 | `cmp word [ecx+0x78], 0x8001` | number of sight blocks |
  | 0xC5E216 | `cmp word [esi+0x78], 0x8001` | centre of a block |
  | 0xC5F3F8 | `cmp ax, 0x8001` | region setter (clears the grid for 0x8001) |
  | 0xC5F606 | `cmp word [edi+0x8C], 0x8001` | position → block |
  | 0xC60869 | `cmp word [edi+0x78], 0x8001` | neighbour blocks |

- The C9 arena's `.dof` has **one** block covering the whole arena. Treated like 0x8001, everybody in the arena sees everybody.
- The 320 grid and the 0x8001 check are constants in the exe. No database row, `.txt` or `.dof` value can change them, so a DLL
  is needed. (The dungeon walk map `AINavData_*.dat` is only used for monster routes, not for sight.)

## What the add-on does

- On load (DllMain, before the server loads its dungeons) it checks the five sites byte for byte. If any byte is not as
  expected, it patches **nothing** and writes why in `DungeonSight.log`.
- Each `cmp …, 0x8001` becomes a `jmp` to a small stub that compares with 0x8001 and then with each listed region, and jumps
  back to the original `jnz` with the zero flag set if any matched. So the listed regions behave exactly like West_China;
  every other region and the open world run the original code.
- Regions come from the ONE ini next to the exe: `dbghelp.ini`, or `GS_silk.ini` when there is no `dbghelp.ini`
  (v2; the old GsSilk v5.3 can only read `GS_silk.ini`, so keep that name while chaining to it):
  ```
  [dungeon_sight]
  regions=-32733
  ```
  Comma list, signed or hex (0x8023). Empty value = off. No ini, or no key = -32733. `DungeonSight.log` shows `Settings file: ...`. Up to 8 regions.
- Exports: every dbghelp function is forwarded to `C:\Windows\SysWOW64\dbghelp.dll` (`src/forwards.h`, same as GsSilk).
- If `dbghelp_gssilk.dll` is next to it, it loads it. That is the GsSilk DLL that was `dbghelp.dll` before, renamed, so
  gift silk, CTF/arena teams and the unique notice filter keep working exactly as before (their own `GS_silk.ini` / `GS_silk.log`).
- The exe on disk is never changed. Nothing else in the server is touched.

## Install (stop the GameServer first)

| GameServer | Steps |
|---|---|
| Already has our `dbghelp.dll` (now GS1–GS4) | 1. rename its `dbghelp.dll` → `dbghelp_gssilk.dll` 2. copy `release/dbghelp.dll` next to `SR_GameServer.exe`  3. add the `[dungeon_sight]` lines to its `GS_silk.ini` |
| Has no `dbghelp.dll` (now GS5–GS8) | copy `release/dbghelp.dll` next to `SR_GameServer.exe` (no ini needed: default -32733) |

Start it. `DungeonSight.log` (next to the exe) must show:
```
Dungeon sight: regions -32733 (0x8023) see whole dof blocks like 0x8001 (5 checks patched)
Loaded dbghelp_gssilk.dll (GsSilk, unchanged; see GS_silk.log)      <- only where GsSilk was installed
```
and `GS_silk.log` still shows its usual `Hooked the price check …` lines. Only the GameServer that hosts region -32733
needs it; on the others it changes nothing.

**Undo:** stop the GameServer, delete `dbghelp.dll` (and the `[dungeon_sight]` lines), rename `dbghelp_gssilk.dll` back to `dbghelp.dll`.

`release/dbghelp.dll` = DungeonSight v2 (one ini), MD5 `10F7957CA0A895088250DAC7C9561A9D`.

Note: the live GS1–GS4 `dbghelp.dll` is the v5.3 GsSilk build (MD5 `CBC7E89C5156C0171F363985854DBE88`; it logs "GsSilk v4").
`../release/dbghelp.dll` (GsSilk v5.8) has this same fix built in with one `dbghelp.ini`, and also switches on the v5.4–v5.6 changes.
Use v5.8 OR this add-on, never both.

## Tests (done 2026-12-16, offline)

`test/at.bat` builds `test/addontest.exe`. The test:
1. copies the real `SR_GameServer.exe` sections to their addresses inside the test process;
2. loads the add-on;
3. runs each of the five patched checks for real. The bytes after each check are replaced in the copy with `setz al / ret`,
   so a call returns 1 when the region counts as "like 0x8001".

Results in three modes, **ALL OK**:

| Mode | 0x8001 | 0x8023 | 0x8030 | 0x8000, 0x8022, 0x8024, 0x0123 |
|---|---|---|---|---|
| `alone`: ini `-32733, 0x8030` | match | match | match | no match |
| `default`: no ini | match | match | no match | no match |
| `chain`: + the live GS1 `dbghelp.dll` as `dbghelp_gssilk.dll` | match | match | match | no match; GsSilk loaded and installed all its hooks as usual |

The test reads `C:\Users\Administrator\Desktop\Joymax_Bins\GameServer\GS1\` (exe and live DLL); change the two paths in
`addontest.cpp` on another PC. It has **not yet been run on a live GameServer**.

Also checked in the West_China code path with a one-block `.dof`:
- block count = number of `.dof` blocks (1 for the arena, never 0);
- neighbours = that block's link list (empty is fine);
- centre = the block's bounding-box centre.

## Build

`build.bat` (VS 2022 Build Tools, x86) → `bin\dbghelp.dll`. Sources: `src/DungeonSightMain.cpp` (DllMain, log, chain-load),
`src/DungeonSight.cpp` (sites, stubs, ini), `src/forwards.h`.
