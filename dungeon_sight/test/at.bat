@echo off
cd /d "%~dp0"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x86 >nul
cl /nologo /EHsc /W3 addontest.cpp /Fe:addontest.exe /link /FIXED /BASE:0x400000 || exit /b 1
for %%m in (alone default chain) do (
  echo ===== %%m
  .\addontest.exe %%m
  type t_%%m\DungeonSight.log
  if exist t_%%m\GS_silk.log type t_%%m\GS_silk.log
)
