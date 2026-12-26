@echo off
rem CTF key test: runs the real SR_GameServer.exe code (mapped, never started) with bin\dbghelp.dll loaded into it.
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
cl /nologo /EHa /W3 /O2 ctfkeytest.cpp /Fe:ctfkeytest.exe /link /FIXED /BASE:0x400000 || exit /b 1
.\ctfkeytest.exe %1
