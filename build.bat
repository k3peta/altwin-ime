@echo off
REM AltWinIME build script for Windows MSYS2

setlocal enabledelayedexpansion

REM Check if mingw-w64 is available
where x86_64-w64-mingw32-g++ > nul 2>&1
if errorlevel 1 (
    echo Error: x86_64-w64-mingw32-g++ not found in PATH
    echo Please install MinGW-w64 (MSYS2) and add it to PATH
    exit /b 1
)

REM Compile icon resource
echo Compiling resources...
x86_64-w64-mingw32-windres app.rc -O coff -o app_res.o

REM Compile
echo Building AltWinIME...
x86_64-w64-mingw32-g++ -std=c++17 -O2 -municode -mwindows -static ^
    -finput-charset=UTF-8 -o AltWinIME.exe main.cpp app_res.o -luser32 -lshell32 -ladvapi32

if errorlevel 1 (
    echo Build failed!
    exit /b 1
)

echo Build successful: AltWinIME.exe
pause
