@echo off
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
cl /nologo /EHsc /W3 hooktest.cpp /Fe:hooktest.exe /link /FIXED /BASE:0x400000 || exit /b 1
.\hooktest.exe %1
