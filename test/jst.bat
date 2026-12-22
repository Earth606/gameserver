@echo off
rem Runs the v7.0 job suit hooks (FlagDevilBlues.cpp) at their real addresses with stub code around them.
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
cl /nologo /EHa /W3 jobsuittest.cpp /Fe:jobsuittest.exe /link /FIXED /BASE:0x400000 || exit /b 1
.\jobsuittest.exe
