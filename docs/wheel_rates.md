# GameServer DLL v6.0: Wheel of Fate / Fortune rates

Files: `dbghelp.dll` (v6.0) + `dbghelp.ini` (all settings: your v5.9 ones + new `[wheel]` section).

## Install (GS1-GS4)
1. Stop the GameServer.
2. Copy `dbghelp.dll` and `dbghelp.ini` next to `SR_GameServer.exe` (replace the old ones).
3. Start it. `GS_silk.log` should show:
   - `GsSilk v6.0 loaded`
   - `Settings: wheel rates = server's own (no [wheel] keys)` (or your rates)
   - `Wheel rates hooked (line count 0x005ED914, option 0x005ED9D2, value 0x005EDA2A / 0x005EDB45)`

With the `[wheel]` keys empty, wheels behave exactly as before. Edit `[wheel]` while the server runs:
the DLL reloads it within a few seconds (log: `Settings reloaded: wheel rates ...`).

## What each key controls
| Key | Roll | Example |
|---|---|---|
| `lines_normal/magic/rare/legend` | number of lines (Wheel of Fate), 10 numbers for 2..11 lines | `lines_legend=300,500,1000,1500,2790,2000,1500,300,100,100` (11 lines 1% instead of 0.1%) |
| `options` | chance each line is an option, % of its DB chance | `options=MATTR_STR:200,MATTR_CRITICAL:0` |
| `values` / `values_str` / `values_int` ... | which value from the option's list, weights lowest first | `values_str=6,5,4,3,2,1` (+7 rarer) |
| `log=1` | log every roll | |

Grades: no seal = normal, Seal of Star = magic, Seal of Moon = rare, Seal of Sun = legend.
Only Wheel of Fate rolls the line count; Wheel of Fortune keeps it. Values are also used by the one-line wheel.

Tested against the real SR_GameServer.exe image (test\wheeltest.cpp): all four calls redirected, 11 lines forced,
50/50 line table, option rates 300/100/0/100/200 measured 43.0/14.4/0.0/14.2/28.4 %, value weights measured;
zerk, sight and old-ini tests still ALL OK. Not yet tried in game.
