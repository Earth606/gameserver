# GameServer DLL v6.1: Wheel of Fate / Fortune rates and rules

Files: `dbghelp.dll` (v6.1) + `dbghelp.ini` (all settings: your v5.9 ones + new `[wheel]` section).

## Install (GS1-GS4)
1. Stop the GameServer.
2. Copy `dbghelp.dll` and `dbghelp.ini` next to `SR_GameServer.exe` (replace the old ones).
3. Start it. `GS_silk.log` should show:
   - `GsSilk v6.1 loaded`
   - `Settings: wheel max_same=1` (plus any rates you set)
   - `Wheel hooked (entry 0x005ED810, keep rule 0x005ED926, line count 0x005ED914, option 0x005ED9D2, value 0x005EDA2A / 0x005EDB45)`

The staged ini sets only `max_same=1` (no option twice on one item); every other `[wheel]` key is empty = as before. Edit `[wheel]` while the server runs:
the DLL reloads it within a few seconds (log: `Settings reloaded: wheel rates ...`).

## What each key controls
| Key | Roll | Example |
|---|---|---|
| `lines_normal/magic/rare/legend` | number of lines (Wheel of Fate), 10 numbers for 2..11 lines | `lines_legend=300,500,1000,1500,2790,2000,1500,300,100,100` (11 lines 1% instead of 0.1%) |
| `options` | chance each line is an option, % of its DB chance | `options=MATTR_STR:200,MATTR_CRITICAL:0` |
| `values` / `values_str` / `values_int` ... | which value from the option's list, weights lowest first | `values_str=6,5,4,3,2,1` (+7 rarer) |
| `options_weapon/armor/shield/accessory` | like `options`, for one item part (wins over `options`) | `options_weapon=MATTR_STR:300` |
| `max_same` | most lines one option may take on an item; 0 = no limit (server), 1 = no duplicates | `max_same=1` |
| `keep_lines` | Fate line count: 1 = server (never below current), 0 = may drop, 2 = never drops | `keep_lines=0` |
| `grade_plain/star/moon/sun` | which `lines_` table each seal uses | `grade_moon=legend` |
| `enabled` | 0 = all wheel rolls are the server's own | |
| `log=1` | log every roll | |

Grades: no seal = normal, Seal of Star = magic, Seal of Moon = rare, Seal of Sun = legend.
Only Wheel of Fate rolls the line count; Wheel of Fortune keeps it. Values are also used by the one-line wheel.

Tested against the real SR_GameServer.exe image (test\wheeltest.cpp): all four calls redirected, 11 lines forced,
50/50 line table, option rates 300/100/0/100/200 measured 43.0/14.4/0.0/14.2/28.4 %, value weights measured;
v6.1: entry stub, keep_lines=2 bytes, grade_star=legend, options_weapon, max_same=1 (2000 items x 4 lines all different) ALL OK;
zerk, sight and old-ini tests still ALL OK. Not yet tried in game.

Weapons have only 6 options in `_RefRnd_MagicOpt`, so with `max_same=1` a weapon with 7+ lines still repeats one (the DLL keeps the last pick after 200 tries).
