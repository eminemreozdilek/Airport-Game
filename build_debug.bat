@echo off
rem Debug build: bin\Aerodrome_debug.exe (no optimisation, debug symbols, keeps a console window).
rem VS Code runs this for Ctrl+Shift+B and before F5.
rem Compiler: MSYS2 UCRT64 in C:\msys64 when it is installed, otherwise tools\w64devkit from setup.bat.
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist external\raylib\lib\libraylib.a (
    echo external\raylib is missing. Run setup.bat first.
    exit /b 1
)
if exist C:\msys64\ucrt64\bin\g++.exe (
    set "GXXDIR=C:\msys64\ucrt64\bin"
) else if exist tools\w64devkit\bin\g++.exe (
    set "GXXDIR=%CD%\tools\w64devkit\bin"
) else (
    echo No compiler found. Run setup.bat first.
    exit /b 1
)
set "PATH=%GXXDIR%;%PATH%"
if not exist bin mkdir bin

set "SRC="
for %%f in (src\*.cpp) do set "SRC=!SRC! %%f"

g++ -std=c++17 -g -O0 -Wall -Wextra %SRC% ^
    -o bin\Aerodrome_debug.exe ^
    -isystem external\raylib\include -Lexternal\raylib\lib ^
    -lraylib -lopengl32 -lgdi32 -lwinmm -static

if errorlevel 1 (
    echo.
    echo BUILD FAILED
    exit /b 1
)
echo Build OK: bin\Aerodrome_debug.exe  [compiler: %GXXDIR%]
