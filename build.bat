@echo off
rem Release build: bin\Aerodrome.exe, made with the toolchain that setup.bat puts in tools\w64devkit.
rem Every src\*.cpp is compiled, so a new source file needs no change here.
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist tools\w64devkit\bin\g++.exe (
    echo tools\w64devkit is missing. Run setup.bat first.
    exit /b 1
)
if not exist external\raylib\lib\libraylib.a (
    echo external\raylib is missing. Run setup.bat first.
    exit /b 1
)
set "PATH=%CD%\tools\w64devkit\bin;%PATH%"
if not exist bin mkdir bin

set "SRC="
for %%f in (src\*.cpp) do set "SRC=!SRC! %%f"

g++ -std=c++17 -O2 -Wall -Wextra %SRC% ^
    -o bin\Aerodrome.exe ^
    -isystem external\raylib\include -Lexternal\raylib\lib ^
    -lraylib -lopengl32 -lgdi32 -lwinmm -static -mwindows

if errorlevel 1 (
    echo.
    echo BUILD FAILED
    exit /b 1
)
echo Build OK: bin\Aerodrome.exe
