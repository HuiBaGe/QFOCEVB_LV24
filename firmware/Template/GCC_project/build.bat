@echo off
setlocal enabledelayedexpansion
:: ============================================================================
:: build.bat - GCC build entry (arm-none-eabi-gcc), GD32F303RC sensorless FOC
::
:: Replaces the Keil build of ..\Keil5_project\Project.uvprojx (target:
:: GD32F303_FOC). Same sources, include paths and defines; see Makefile for
:: the option mapping and README.md (Chinese) for the outputs.
::
:: NOTE: keep this file ASCII-only. cmd.exe mis-reads UTF-8 comment blocks
::       (starts executing fragments of them) depending on their content.
::
:: Usage:
::   build.bat            build -> build\Project.elf / .hex / .bin / .map / .jscope.txt
::   build.bat clean      clean build\, then full rebuild
::   build.bat flash      build + J-Link download (download.bat)
::   build.bat OPT=-Os    override optimisation (default -O2 + LTO)
::
:: J-Scope: load build\Project.elf, not the HEX/BIN.
::         Variables to watch: listed at the end of the build and in
::         build\Project.jscope.txt (address, size, type, struct members).
::
:: Toolchain:  arm-none-eabi-gcc from PATH, or set GCC_PATH = its bin folder
:: GNU make:   make / mingw32-make from PATH, or set MAKE_PATH = its folder,
::             or one of the usual installation folders (see below)
:: ============================================================================
cd /d "%~dp0"

:: Pause at the end when started by double-click, so the window stays open.
:: Explorer launches a double-clicked script as:  cmd /c ""...\build.bat" "
:: (recognised by that trailing quote-space-quote), so cmd / Git Bash / IDE runs
:: do not pause.
:: DQ is ONE double quote: with "set "DQ="" cmd strips the outer quotes only
:: ("set "DQ=" would define an EMPTY variable and the last test never matches).
set "PAUSE_ON_EXIT="
set "DQ=""
set "CL=!cmdcmdline!"
set "CL=!CL:%~f0=!"
if not "!CL!"=="!cmdcmdline!" if "!CL:~-2!"==" !DQ!" if "!CL:~-3,1!"=="!DQ!" set "PAUSE_ON_EXIT=1"
set "RC=0"

:: ========== arm-none-eabi-gcc: PATH, GCC_PATH, or an Arm GNU Toolchain install
if defined GCC_PATH set "PATH=%GCC_PATH%;%PATH%"
where arm-none-eabi-gcc >nul 2>nul
if errorlevel 1 (
    for /d %%d in ("%ProgramFiles(x86)%\GNU Arm Embedded Toolchain\*" "%ProgramFiles%\Arm GNU Toolchain arm-none-eabi\*") do (
        if not defined GCC_DIR if exist "%%~d\bin\arm-none-eabi-gcc.exe" (
            set "PATH=%%~d\bin;%PATH%"
            set "GCC_DIR=1"
        )
    )
)
where arm-none-eabi-gcc >nul 2>nul
if errorlevel 1 (
    echo [ERROR] arm-none-eabi-gcc not found. Add its bin folder to PATH, or set GCC_PATH.
    goto :fail
)
for /f "delims=" %%v in ('arm-none-eabi-gcc --version ^| findstr /i /l /c:"arm-none-eabi-gcc"') do echo [INFO] %%v

:: ========== GNU make: PATH, MAKE_PATH, or an MSYS2 / mingw64 install (last one: this PC)
if defined MAKE_PATH set "PATH=%MAKE_PATH%;%PATH%"
set "MAKE="
where make >nul 2>nul
if not errorlevel 1 set "MAKE=make"
if not defined MAKE (
    where mingw32-make >nul 2>nul
    if not errorlevel 1 set "MAKE=mingw32-make"
)
if not defined MAKE (
    for %%d in ("%ProgramFiles%\mingw64\bin" "%SystemDrive%\msys64\mingw64\bin" "%SystemDrive%\msys64\usr\bin" "D:\ProgramFiles\mingw64\bin") do (
        if not defined MAKE if exist "%%~d\mingw32-make.exe" (
            set "PATH=%%~d;%PATH%"
            set "MAKE=mingw32-make"
        )
    )
)
if not defined MAKE (
    echo [ERROR] GNU make not found. Install make or mingw32-make, or set MAKE_PATH to its folder.
    goto :fail
)
echo [INFO] %MAKE%

:: ========== build
:: Arguments are handed to make as ONE string: "%1 %2 ..." would split
:: "OPT=-Os" at '=' because cmd treats '=' as an argument separator
set "MARGS=%*"
if /i "%~1"=="clean" (
    "%MAKE%" clean
    if errorlevel 1 goto :fail
    set "MARGS=%MARGS:*clean=%"
)

"%MAKE%" %MARGS%
if errorlevel 1 goto :fail

echo [OK] build finished: build\Project.elf  build\Project.hex  build\Project.bin
echo      J-Scope: load build\Project.elf; variable list: build\Project.jscope.txt
goto :end

:fail
set "RC=1"
echo [ERROR] build failed

:end
if defined PAUSE_ON_EXIT pause
exit /b %RC%
