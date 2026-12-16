# GameServer DLL v5.5: uniques give no zerk

**What it does:** a unique (Rarity 3, and Rarity 8 "unique 2") no longer fills the zerk gauge of the player who
kills it. That player also gets nothing to share with the party. Normal monsters, champions and giants give zerk as
before.

**How (SR_GameServer.exe, image base 0x480000):** the zerk formula `0x493F00` picks a branch by the monster's rarity.
For rarity 3 and 8 the branch at `0x494017` sets 5 points and chance 20000/10000, which is a guaranteed full zerk.
The DLL writes 4 bytes there, `31 FF EB 0C` (`xor edi,edi` / `jmp 0x494027`). The chance becomes 0, so the
roll never passes. The formula's only caller is the monster-kill reward (`0x6BD875`). The DLL checks the bytes and
the rarity table first; if anything differs it logs "NOT installed" and changes nothing.

## Files

- `C:\Users\Administrator\Desktop\Power Client\_RE\proposed\gs_unique_zerk\dbghelp.dll`: v5.5, MD5 `4893520D3F893AA8B7E16856B795EF7E`.
- Source: `C:\Users\Administrator\Desktop\Power Client\GameServerSilkDLL\src\UniqueZerk.cpp` (new) and
  `GsSilk.cpp` (4 lines added).
- Test: `C:\Users\Administrator\Desktop\Power Client\GameServerSilkDLL\test\zerktest.cpp` / `zt.bat`. It copies the
  real exe image into a test process and checks the patch, the live switch off and the live switch back on.
  Result: ALL OK.

## Install

The GameServers run an older DLL (MD5 CBC7E89C...). v5.5 = v5.4 (staged, not installed yet) plus this switch.

1. Stop GS1-GS4.
2. Copy `dbghelp.dll` next to `SR_GameServer.exe` in GS1-GS4. Keep the old one as `dbghelp_old.dll` if you like.
3. Optional, in each `GS_silk.ini` (default is on when the key is missing):

   ```ini
   [unique]
   no_zerk=1
   ```

   Set `no_zerk=0` to give uniques their full zerk back. The DLL reads this live within 5 s; no restart needed.
4. Start the GameServers. Each `GS_silk.log` should show:
   `Unique zerk: uniques (rarity 3/8) give NO zerk on the last hit`.
5. Test: kill a unique with an empty zerk gauge; the gauge stays empty. Kill normal mobs; zerk still fills.

## Undo

Set `no_zerk=0`, or put the old `dbghelp.dll` back.
