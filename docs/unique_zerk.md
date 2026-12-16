# GameServer DLL v5.6: uniques give no zerk (always on)

**What it does:** a unique (Rarity 3, and Rarity 8 "unique 2") no longer fills the zerk gauge of the player who
kills it. That player also gets nothing to share with the party. Normal monsters, champions and giants give zerk as
before.

**How (SR_GameServer.exe, image base 0x480000):** the zerk formula `0x493F00` picks a branch by the monster's rarity.
For rarity 3 and 8 the branch at `0x494017` sets 5 points and chance 20000/10000, which is a guaranteed full zerk.
The DLL writes 4 bytes there, `31 FF EB 0C` (`xor edi,edi` / `jmp 0x494027`). The chance becomes 0, so the
roll never passes. The formula's only caller is the monster-kill reward (`0x6BD875`). The DLL checks the bytes and
the rarity table first; if anything differs it logs "NOT installed" and changes nothing.

## Files

- `C:\Users\Administrator\Desktop\Power Client\_RE\proposed\gs_unique_zerk\dbghelp.dll`: v5.6, MD5 `ABF82AB50E916A977F64743CF869E396`.
- Source: `C:\Users\Administrator\Desktop\Power Client\GameServerSilkDLL\src\UniqueZerk.cpp` (new) and
  `GsSilk.cpp` (2 lines added: include + install call).
- Test: `C:\Users\Administrator\Desktop\Power Client\GameServerSilkDLL\test\zerktest.cpp` / `zt.bat`. It copies the
  real exe image into a test process and checks the patch is on at load and stays on after the ini is re-read
  (even with an old `no_zerk=0` line).
  Result: ALL OK.

## Install

The GameServers run an older DLL (MD5 CBC7E89C...). v5.6 = v5.4 (staged, not installed yet) plus this change. There is no ini setting: it is always on.

1. Stop GS1-GS4.
2. Copy `dbghelp.dll` next to `SR_GameServer.exe` in GS1-GS4. Keep the old one as `dbghelp_old.dll` if you like.
3. Start the GameServers. Each `GS_silk.log` should show:
   `Unique zerk: uniques (rarity 3/8) give NO zerk on the last hit`.
4. Test: kill a unique with an empty zerk gauge; the gauge stays empty. Kill normal mobs; zerk still fills.

## Undo

Put the old `dbghelp.dll` back and restart that GameServer (no ini switch any more).
