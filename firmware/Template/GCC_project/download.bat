@echo off
setlocal enabledelayedexpansion
:: ============================================================================
:: download.bat - flash build\Project.hex with J-Link (SWD), then reset and run.
::
:: GCC counterpart of the Keil-side script Keil5_project\UserTools\download.bat.
:: The Keil project has its "After Build" programs switched off, so downloading
:: is a separate, explicit step here too:
::
::   build.bat               compile -> build\Project.hex / .bin / .elf
::   download.bat  (or build.bat flash)  flash build\Project.hex
::
::   [1] check build\Project.hex
::   [2] generate the J-Link script: reset+halt -> erase App region -> load HEX -> reset and run
::   [3] run J-Link Commander (output shown live), check its exit code
::
:: Image: build\Project.hex (starts at 0x08000000, no bootloader). A Keil HEX can be
::        flashed the same way:   set HEX=..\Keil5_project\output\Project.hex
:: Erase range (App code ONLY): 0x08000000 .. 0x0803DFFF (248 KB, 124 pages), as the Keil script.
::   J-Link syntax is "erase <StartAddr>, <EndAddr>": the 2nd parameter is the END address.
::   Untouched: APP_INFO (0x0803E000) / DeviceInfo (0x0803E800) / reserved page (0x0803F000)
::              / MotorParams (0x0803F800)
::   ERASE_APP=false skips the region erase; J-Link then erases only the pages the image covers.
::
:: The .bin is not flashed here: it is for tools that take raw binaries (load address 0x08000000).
::
:: Dry run (print the J-Link script, no erase / no flash):
::   set DRY_RUN=true&& download.bat
::
:: NOTE: keep this file ASCII-only (see build.bat).
:: ============================================================================

cd /d "%~dp0"

:: ========== Configuration ==========
:: (values are checked after blanks are removed: "set X=true && ..." stores "true " with a
::  trailing blank, which would otherwise silently fail the comparison and turn a dry run into a
::  real download)
if not defined HEX set HEX=build\Project.hex
:: ERASE_APP: true = erase the App region before loading (stale code beyond the new image is removed)
if not defined ERASE_APP set ERASE_APP=true
set "ERASE_APP=%ERASE_APP: =%"
set ERASE_ADDR=0x08000000
set ERASE_END=0x0803DFFF

set JLINK_DEVICE=GD32F303RC
set JLINK_IF=SWD
set JLINK_SPEED=4000
:: J-Link lookup: default SEGGER install path first, then the other versions of this PC
set JLINK_SEGGER="C:\Program Files (x86)\SEGGER\JLink\JLink.exe"
set JLINK_V876="C:\Program Files (x86)\SEGGER\JLink_V876\JLink.exe"
set JLINK_V700="D:\danny\code\motor\GD\JLink_V700\JLink_V700\JLink.exe"
:: DRY_RUN: true = only print the J-Link script, do not erase or flash
if not defined DRY_RUN set DRY_RUN=false
set "DRY_RUN=%DRY_RUN: =%"
set "RC=0"

:: Pause at the end when started by double-click, so the window stays open
:: (Explorer launches a double-clicked script as  cmd /c ""...\download.bat" ").
:: DQ is ONE double quote: with "set "DQ="" cmd strips the outer quotes only
:: ("set "DQ=" would define an EMPTY variable and the last test never matches).
set "PAUSE_ON_EXIT="
set "DQ=""
set "CL=!cmdcmdline!"
set "CL=!CL:%~f0=!"
if not "!CL!"=="!cmdcmdline!" if "!CL:~-2!"==" !DQ!" if "!CL:~-3,1!"=="!DQ!" set "PAUSE_ON_EXIT=1"

:: ========== [1] image
if not exist "%HEX%" (
    echo [ERROR] image not found: %HEX%  -- run build.bat first
    goto :fail
)
echo [OK] image: %HEX%

:: ========== resolve J-Link
set JLINK_EXE=
if exist %JLINK_SEGGER% set JLINK_EXE=%JLINK_SEGGER%
if not defined JLINK_EXE if exist %JLINK_V876% set JLINK_EXE=%JLINK_V876%
if not defined JLINK_EXE if exist %JLINK_V700% set JLINK_EXE=%JLINK_V700%
if not defined JLINK_EXE (
    echo [ERROR] J-Link Commander not found:
    echo        %JLINK_SEGGER%
    echo        %JLINK_V876%
    echo        %JLINK_V700%
    goto :fail
)

:: ========== [2] generate the J-Link script
set JLINK_SCRIPT=jlink_script.tmp
echo [2] J-Link script: erase App region %ERASE_ADDR% ~ %ERASE_END%, loadfile, reset, run
(
    echo r
    echo h
    if /i "%ERASE_APP%"=="true" echo erase %ERASE_ADDR%, %ERASE_END%
    echo loadfile %HEX%
    echo r
    echo g
    echo exit
) > "%JLINK_SCRIPT%"

if /i "%DRY_RUN%"=="true" (
    echo [DRY_RUN] J-Link would be invoked with:
    echo     %JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -AutoConnect 1 -ExitOnError 1 -CommandFile "%JLINK_SCRIPT%"
    echo ---- jlink_script.tmp ----
    type "%JLINK_SCRIPT%"
    echo ---------------------------
    del "%JLINK_SCRIPT%" 2>nul
    goto :end
)

:: ========== [3] erase + flash
:: J-Link writes straight to this console, nothing is redirected: a redirected J-Link stays
:: silent until it exits, so a stuck probe or a J-Link dialog window would look like a hang.
:: -ExitOnError 1 makes J-Link Commander stop at the first failed command.
echo [3] Downloading to %JLINK_DEVICE% ...
echo     J-Link: %JLINK_EXE%
echo     J-Link output follows. A normal run takes several seconds (region erase + program + verify).
echo     If nothing appears: look for a J-Link dialog window, then check probe and target power.
%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -AutoConnect 1 -ExitOnError 1 -CommandFile "%JLINK_SCRIPT%"
set JLINK_ERROR=%errorlevel%

if not "%JLINK_ERROR%"=="0" (
    echo [ERROR] J-Link execution failed, error code %JLINK_ERROR% - see J-Link output above
    del "%JLINK_SCRIPT%" 2>nul
    goto :fail
)

echo [OK] downloaded %HEX%, target reset and running
del "%JLINK_SCRIPT%" 2>nul
goto :end

:fail
set "RC=1"
echo [ERROR] download failed

:end
if defined PAUSE_ON_EXIT pause
exit /b %RC%
