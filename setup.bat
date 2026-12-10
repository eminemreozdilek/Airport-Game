@echo off
rem First step on a new computer: downloads the compiler and raylib listed in requirements.txt.
rem Safe to run again: what is already there is kept.
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0setup.ps1" %*
set "RESULT=%errorlevel%"
if not "%RESULT%"=="0" (
    echo.
    echo SETUP FAILED
)
rem Started by double click: keep the window open so the result can be read.
echo %cmdcmdline% | findstr /i /c:"%~nx0" >nul && pause
exit /b %RESULT%
