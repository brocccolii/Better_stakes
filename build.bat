@echo off
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
if not exist build mkdir build
del /q build\*.dll build\*.exe 2>nul
set LINK=user32.lib
set FLAGS=/nologo /std:c++17 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /O2 /W4 /EHsc /MT /Fobuild\
cl %FLAGS% /LD src\hooks.cpp src\slopes.cpp src\panel.cpp src\controls.cpp src\sync.cpp src\dllmain.cpp /Fe:build\road_stakes.dll || exit /b 1
cl %FLAGS% /LD loader\test_loader.cpp /Fe:build\version.dll || exit /b 1
cl %FLAGS% tests\road_profile_test.cpp /Fe:build\road_profile_test.exe || exit /b 1
cl %FLAGS% tests\sync_test.cpp src\slopes.cpp src\sync.cpp /Fe:build\sync_test.exe || exit /b 1
cl %FLAGS% tests\game_code_test.cpp src\hooks.cpp src\slopes.cpp src\panel.cpp src\controls.cpp src\sync.cpp /Fe:build\game_code_test.exe || exit /b 1
