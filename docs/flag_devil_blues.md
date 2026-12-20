# Flag / Devil blues (v6.5, `src/FlagDevilBlues.cpp`)

Goal: new magic stones that add our own blues to Flags (`avatar_extra`, TypeID 3/1/13/4) and Devil attaches
(`avatar_mail_addon`, 3/1/13/3) in the normal alchemy window, at most 4 blues per item. The data side (8 blues
`MATTR_GEMINI_*` 595-602, 8 stones 46442-46449, Minor Gold tab) is a separate SQL + client package.

## How the GameServer adds a blue with a magic stone (image base 0x480000)

- `CEnchant_EnchantMagicStone` (vtable 0xDD812C), slot 10 = 0x5EF620 (`_BlessItem`). Item = `[this+8]+0x25AE`,
  stone = `+0x25BA`; the stone ref's `Desc1_128` (std::string at ref+0x2A8) names the blue.
- The blue's level row is found by name (0x90CCE0). Stone degree (`Param1`, ref+0x2A0) must equal the item degree
  0x530C40 (equipment: (ItemClass-1)/3+1; every Flag and Devil has ItemClass 1 -> degree 1).
- 0x90D470 -> 0x916E70 checks the blue's own `AvailItemGroup1..10` against the item (not `_RefMagicOptAssign`).
  Group names are parsed at 0x917882: avatar_helm 0x010D0430, avatar_mail 0x020D0430, avatar_mail_addon 0x030D0430,
  avatar_extra 0x040D0430 (packed TypeID: bits 4-9 TID1, 10-15 TID2, byte 2 TID3, byte 3 TID4).
- Limit: 0x54AC60 thiscall(item) -> 0 when 0x568660 says the type takes no blues, else **12**
  (`MaxMagicOptCount` is not read). Used at 0x5EF695 (`cmp bl,al / ja fail`, bl = blues now) and 0x5EFA59
  (`cmp [esp+13],al / jae fail`, only for a blue the item does not have yet).
- Same FourCC already on the item (0x54D0B0) -> 0x54B220 replaces that slot (no stacking).
- Value: the level row's value object (factory 0x9180F0, by FourCC). Avatar FourCCs (`stra inta avhr aver avhp avmp
  drua mdia` ...) use class 0x9164F0 (vtable 0xE02E38): Param2 -> +0xC, Param3 -> +0x10 (min), Param4 -> +0x14 (max);
  vfunc +8 (0x916570) = random min..max. Param3 = Param4 gives a fixed value.
- Random avatar blues on drops come only from `_RefMagicOptAssign`, so new rows never appear by chance.
- Server debug texts (0xDC2F00): `Ava mdia +%d%%`, `Ava daru +%d%%`, `Ava str +%d` -> MDIA/DRUA values are percent.

## The patch

Both `call 0x54AC60` in `_BlessItem` (and only those) are pointed at `FdMaxHook`: it calls the original and, for a
13/4 item returns `[flag_devil] flag_max`, for 13/3 `devil_max` (default 4 each), else the original value.
Install checks that both sites are `E8 -> 0x54AC60`, else logs `Flag/Devil blues NOT installed`.

Settings (`dbghelp.ini`, live): `[flag_devil] enabled=1 flag_max=4 devil_max=4 log_each=0`.

Test: `FdMax` unit test with fake items (flag 13/4 -> 4, devil 13/3 -> 4, avatar mail/helm/other -> 12,
game 0 -> 0, off -> 12, max change live, no data pointer -> original). In-game test still to do.
