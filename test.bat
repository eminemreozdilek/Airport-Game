@echo off
rem Builds and runs the tests (tests\Makefile): bin\tests.exe, the unit and scenario tests.
rem   test.bat            build, then run every test
rem   test.bat <filter>   only the tests whose name contains <filter>
rem   test.bat --tutorial also plays TUTORIAL 2 click by click in the game (a window opens)
rem Compiler: MSYS2 UCRT64 in C:\msys64 when it is installed, otherwise tools\w64devkit from setup.bat.
setlocal
cd /d "%~dp0"
if not exist external\raylib\lib\libraylib.a (
    echo external\raylib is missing. Run setup.bat first.
    exit /b 1
)
if not exist tools\w64devkit\bin\make.exe (
    echo tools\w64devkit is missing ^(make^). Run setup.bat first.
    exit /b 1
)
set "GXXDIR=%CD%\tools\w64devkit\bin"
if exist C:\msys64\ucrt64\bin\g++.exe set "GXXDIR=C:\msys64\ucrt64\bin"
set "PATH=%GXXDIR%;%CD%\tools\w64devkit\bin;%PATH%"
if not exist bin mkdir bin
make -f tests\Makefile -j%NUMBER_OF_PROCESSORS% CXX=g++
if errorlevel 1 (
    echo.
    echo TEST BUILD FAILED
    exit /b 1
)
if "%~1"=="--tutorial" goto tutorial
bin\tests.exe %*
exit /b %errorlevel%

:tutorial
bin\tests.exe
if errorlevel 1 exit /b 1
rem the game plays TUTORIAL 2 by itself with injected clicks and checks the airport it built
bin\Aerodrome_test.exe --autoplay test
exit /b %errorlevel%
