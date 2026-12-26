# Capture the Flag: the key only from close by (v7.6, `src/CtfKey.cpp`) - 2026-12-25

## The bug
Each team starts locked in its own base. One of its monsters carries the key; it drops where that monster died. The GameServer
gave the key to **whoever clicked it, from any distance**. An enemy could click the other team's key: the key vanished, the
enemy's own (already open) door was "opened" again, and the other team stayed locked in. The flagpoles do have a distance check
(1.5 m); the key never got one.

## The fix
| Click on the key | Result |
|---|---|
| Within `key_radius` metres | Taken, as before |
| Further away | "The object is too far.", the character walks to the key (`walk=1`), a second click takes it |
| A team whose door is open already (`key_once=1`) | "The behavior is not allowed." |
| A player without a team (GM) | "The behavior is not allowed." (the game would write outside its list) |

The distance is measured along the ground with the game's own function (0x53CC60), height is ignored.

## Where it hooks
- `0x729B4D` (key) and `0x729BA2` (flag) inside the CTF world's OnSelectObj handler `0x729AC0`. Refused = the handler's own result 3,
  which makes the click function `0x62F2E0` answer `0xB045` error 3 (nothing selected, so the next click is sent again).
- `0x791750` "give the key" has only this one caller, so there is no other way to take a key.
- The walk enters the flagpole click `0x78EDB0` at `0x78EF11`, its own "too far: walk there" part.
- Nothing is installed when any of these bytes differ (`CTF key NOT installed: ...` in the log).

## Can a key drop out of reach?
No. The base monsters are placed by the game's walk code (`0x730170` -> `0xC399B0`), in a straight line from the base centre and stopped by
walls, and they move with the same code. The key drops where the monster died (`0x790B30`, radius 0), so it lies on ground a player can reach.

## Settings (`dbghelp.ini`, live)
`[ctf] key_radius=3` (metres, 0 = any distance, minimum 1.5), `key_once=1`, `walk=1` (also on / off), `flag_radius=0` (same limit for the
flag on the ground, off). `key_radius=0` and `key_once=0` together = the original game.

## Log (`GS_silk.log` of the GameServer that runs the CTF, GS2)
`CTF key installed (v7.6)` at start; `CTF key: CharID 621 (red team) took it from 1.2 m`; `CTF key: CharID 621 refused, 10.4 m away (limit 3.0 m)`.

## Tested
`test/ck.bat`: the real SR_GameServer code (mapped, not started) with fake network, world and team objects: 44 checks, plus
`ctfkeytest.exe wrong <address>` for changed bytes. Not tested in game yet.
