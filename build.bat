@echo off
rem Builds bin\dbghelp.dll (32-bit proxy for SR_GameServer.exe: device-4 silk from SK_Silk).
setlocal
cd /d "%~dp0"
set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat"
if not exist "%VCVARS%" (echo vcvarsall.bat not found & exit /b 1)
call "%VCVARS%" x86 >nul || exit /b 1
if not exist bin mkdir bin
if not exist obj mkdir obj
cl /nologo /O2 /MT /W3 /EHa /GS- /LD /Foobj\ src\GsSilk.cpp /Fe:bin\dbghelp.dll /link /DLL /SAFESEH:NO kernel32.lib odbc32.lib || exit /b 1
echo Built bin\dbghelp.dll
