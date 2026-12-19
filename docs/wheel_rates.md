# GameServer DLL v6.2: Wheel of Fate / Fortune rates, rules, success and per-item settings

Files: `dbghelp.dll` (v6.2) + `dbghelp.ini` (all settings: your v5.9 ones + new `[wheel]` section).

## Install (GS1-GS4)
1. Stop the GameServer.
2. Copy `dbghelp.dll` and `dbghelp.ini` next to `SR_GameServer.exe` (replace the old ones).
3. Start it. `GS_silk.log` should show:
   - `GsSilk v6.2 loaded`
   - `Settings: wheel max_same=1` (plus any rates you set)
   - `Wheel hooked (entry 0x005ED810, success roll 0x005E7913, keep rule 0x005ED926, line count 0x005ED914, option 0x005ED9D2, value 0x005EDA2A / 0x005EDB45)`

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
| `success` | chance in % that the wheel works; empty = server (stone Param2 = 100, always) | `success=70` |
| `log=1` | log every roll | |

Grades: no seal = normal, Seal of Star = magic, Seal of Moon = rare, Seal of Sun = legend.
Only Wheel of Fate rolls the line count; Wheel of Fortune keeps it. Values are also used by the one-line wheel.

Tested against the real SR_GameServer.exe image (test\wheeltest.cpp): all four calls redirected, 11 lines forced,
50/50 line table, option rates 300/100/0/100/200 measured 43.0/14.4/0.0/14.2/28.4 %, value weights measured;
v6.1: entry stub, keep_lines=2 bytes, grade_star=legend, options_weapon, max_same=1 (2000 items x 4 lines all different) ALL OK;
zerk, sight and old-ini tests still ALL OK. Not yet tried in game.

Weapons have only 6 options in `_RefRnd_MagicOpt`, so with `max_same=1` a weapon with 7+ lines still repeats one (the DLL keeps the last pick after 200 tries).

## Special rates for one item (v6.2)
Add a section `[wheel:CODENAME]` with any `[wheel]` keys; keys left out come from `[wheel]`.
CODENAME is the item being wheeled or the wheel stone. `NAME_*` matches every codename that starts with `NAME_`
(one `*`, at the end). Item section beats stone section; exact beats `*`; a longer `*` beats a shorter one.

```ini
[wheel:ITEM_CH_SWORD_11_C_RARE]
success=50
lines_legend=0,0,0,0,0,0,0,0,5000,5000

[wheel:ITEM_EU_*]
options=MATTR_INT:200

[wheel:ITEM_MALL_ARCHEMY_MAGICSTONE_RND_ALL_N_HOLD]
success=80
```
The log shows each section when loaded (`Settings: [wheel:...] ...`); with `log=1` each wheel logs the item, the stone
and which section it used.

On a failed success roll the server's own fail path runs (0x5E7926). The mall wheels have Param2 = 100, so that path
was never used before: check in game what the client shows and whether the stone is used up before setting `success`
below 100 for players.

v6.2 test: item and stone sections, exact vs `*`, inheritance, success=25 measured 24.3%, success=0/100, server roll kept
(`rand()%100 <= chance`), short (inline) codenames, bad pointers -> no crash. ALL OK.

## Full control of the result (v6.3)
Three more keys, in `[wheel]` or any `[wheel:CODENAME]` section (live reload):

| Key | What it does |
|---|---|
| `line_count=6` | Wheel of Fate: exactly this many lines (2..11). Beats the `lines_` tables. |
| `force=MATTR_STR,MATTR_STR,MATTR_INT,*` | The option of each line in order; `*` = picked as usual. Forced options ignore `max_same` / `options=`. One the item part can't have is logged and that line is picked as usual (up to 5000 server picks are tried). |
| `amount_<OPTION>=` | The value: a number (used as is), `max` / `min` (of the server's list for the item's degree) or `a-b` (a list value in range, even pick; none in range = any number a..b). OPTION = codename (`amount_MATTR_STR`) or FourCC (`amount_str`, also covers `MATTR_STR_SET` and the one-line wheel). Codename beats FourCC, both beat `values_`. |

Blues asked for: STR `MATTR_STR` (str), INT `MATTR_INT` (int), Crit `MATTR_CRITICAL` (cri), Attack rate `MATTR_HR` (hr),
Freeze `MATTR_RESIST_FROSTBITE` (fz, accessories).

How the value knows its option: per line the server calls the option pick (0x5ED9D2), then the value (0x5EDA2D); the
pick hook keeps the name for the next value call. The one-line wheel (0x5EDB4A) has no pick, so only FourCC keys apply.

```ini
[wheel:ITEM_CH_SWORD_12_*]
line_count=6
force=MATTR_STR,MATTR_INT,MATTR_CRITICAL,MATTR_HR,*,*
amount_MATTR_STR=max
amount_MATTR_INT=max
amount_MATTR_CRITICAL=max
amount_MATTR_HR=max
```

v6.3 test: line_count, force (2x STR with max_same=1, `*`, impossible option -> no hang), amount max / number / range /
FourCC fallback without a pick, values_ still used without amount_. ALL OK (with zerk, sight, fb). Not yet tried in game.

## Pity counter (v6.4)
```
Pity counter (v6.4), Wheel of Fortune only. [pity] in dbghelp.ini, live reload:
  fortune_chest=MATTR_STR:8:30000      OPTION:lines:guarantee[:start]   (start default 25000 for 30000)
  fortune_chest_lines=11               the chest must have this many lines to count
  file=wheel_pity.txt                  counters, "ID64 count" per line; every GameServer must use the same file
What counts: a Wheel of Fortune spin (stone Param3 = 2) on a chest (TypeID4 3 of garment / protector / armor,
CH and EU) with 11 lines. Wheel of Fate, the one-line wheel, other parts and other line counts: server rolls.
Key: the item's own ItemDBID (_Items.ID64), read with the item's vtable +0x434, the same call the server makes
on the wheeled item at 0x5EC76D. Same DB for all GameServers, so restarts and server moves keep the count.
  spins 1..25000      never 8 STR (at most 7; without this ~42% of chests would have 8+ STR by spin 20000:
                      a chest line is STR 15% in _RefRnd_MagicOpt)
  spins 25001..30000  chance 1/(30001 - spin), so the hit comes evenly across the window (median ~27500)
  spin 30000          always
  hit                 exactly 8 STR on random lines, the other 3 the usual pick without STR; values untouched
                      (each STR line 1..8 even); the counter goes back to 0
max_same must be 0 (set in the shipped ini). Each counted spin is logged, e.g.
  Wheel pity: item 123456789 spin 27341 of 30000 -> HIT: forced the lines below, counter back to 0
  Wheel pity: item 123456789: 8 x MATTR_STR on lines 1,2,4,5,6,8,9,11
Safety: at start the DLL checks the bytes at 0x5ED8E7 (stone kind), 0x5EC76D (ItemDBID call) and 0x54AB90 (line
count). Any difference: "Wheel pity NOT installed" and the pity stays off; the other hooks keep their own check
("Wheel rates NOT installed" = nothing changed at all).
Tested on the mapped exe copy (test\wt.bat, window 251..300 for speed): 60 chests all hit in 251..300, never
before; every hit exactly 8 STR; never more than 7 STR without a hit; counter file re-read each spin (edited to
299 -> spin 300 hits); head / Fate / 10-line chest / no DBID not counted. Not tried in game yet.
```
