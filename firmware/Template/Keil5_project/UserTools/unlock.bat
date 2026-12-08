@echo off
chcp 65001 >nul 2>&1
setlocal enabledelayedexpansion

:: ============================================================================
:: unlock.bat - GD32F350 Flash unlock (clear SPC=0xCC set by app_dev_security_lock)
::
:: Register sequence is taken from the PROVEN RemoveRDP.log flow:
::   FMC state reset (LK) -> KEY/OBKEY unlock x2 -> clear STAT error flags
::   -> WS config -> OBWEN -> OBER erase -> program SPC=0xA5 + USER=0x00FF
::   -> FMC lock. Option bytes reload on next reset, SPC back to 0xA5.
::   (NO mass-erase path: it latches WPERR in STAT and blocks further ops)
::
:: Timing design - connect hammering inside ONE session:
::   The locked APP remuxes PA13/PA14 to GPIO ~2s after every reset.
::   J-Link startup takes ~2-3s, so a single connect per invocation tends to
::   MISS the bootloader window (phase-locked miss). This script re-issues
::   "connect" many times inside one session (~15s): press RESET at ANY
::   moment during the session and the next block catches the window.
::   Blocks are idempotent - failed blocks no-op, one success completes it.
::
:: USAGE:
::   1. start unlock.bat
::   2. press RESET on the board at any moment during the next ~15 seconds
::   3. up to 5 session retries
::
:: WARNING: SPC removal triggers full chip erase per silicon design.
::   Bootloader / APP / DEVINFO (device KEY) / motor params are ALL lost.
:: ============================================================================

:: Switch to script directory
cd /d "%~dp0"

:: ========== Configuration ==========
set JLINK_DEVICE=GD32F303CB
set JLINK_IF=SWD
set JLINK_SPEED=100
set JLINK_V700="D:\danny\code\motor\GD\JLink_V700\JLink_V700\JLink.exe"
set JLINK_SEGGER="C:\Program Files (x86)\SEGGER\JLink\JLink.exe"
set RETRY=5
:: ====================================

del jlink_unlock_main.tmp jlink_unlock_out.tmp 2>nul

:: ========== Resolve J-Link executable ==========
set JLINK_EXE=
if exist %JLINK_V700% set JLINK_EXE=%JLINK_V700%
if not defined JLINK_EXE if exist %JLINK_SEGGER% set JLINK_EXE=%JLINK_SEGGER%
if not defined JLINK_EXE (
    echo [ERROR] J-Link not found: %JLINK_V700% or %JLINK_SEGGER%
    exit /b 1
)

:: build the hammering session script (RemoveRDP sequence x4 + verify)
> jlink_unlock_main.tmp (
    echo connect
    echo r
    echo Sleep 10
    echo w4 0x40022010, 0xC0
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x4002200C, 0x707
    echo w4 0x40022000, 0x630
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0220
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0260
    echo w4 0x40022010, 0x0270
    echo w2 0x1FFFF800, 0x5AA5
    echo Sleep 100
    echo w2 0x1FFFF802, 0x00FF
    echo Sleep 100
    echo w4 0x40022010, 0x80
    echo Sleep 300
    echo connect
    echo r
    echo Sleep 10
    echo w4 0x40022010, 0xC0
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x4002200C, 0x707
    echo w4 0x40022000, 0x630
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0220
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0260
    echo w4 0x40022010, 0x0270
    echo w2 0x1FFFF800, 0x5AA5
    echo Sleep 100
    echo w2 0x1FFFF802, 0x00FF
    echo Sleep 100
    echo w4 0x40022010, 0x80
    echo Sleep 300
    echo connect
    echo r
    echo Sleep 10
    echo w4 0x40022010, 0xC0
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x4002200C, 0x707
    echo w4 0x40022000, 0x630
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0220
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0260
    echo w4 0x40022010, 0x0270
    echo w2 0x1FFFF800, 0x5AA5
    echo Sleep 100
    echo w2 0x1FFFF802, 0x00FF
    echo Sleep 100
    echo w4 0x40022010, 0x80
    echo Sleep 300
    echo connect
    echo r
    echo Sleep 10
    echo w4 0x40022010, 0xC0
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x40022004, 0x45670123
    echo w4 0x40022004, 0xCDEF89AB
    echo w4 0x40022008, 0x45670123
    echo w4 0x40022008, 0xCDEF89AB
    echo w4 0x4002200C, 0x707
    echo w4 0x40022000, 0x630
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0220
    echo w4 0x40022010, 0x0200
    echo w4 0x40022010, 0x0260
    echo w4 0x40022010, 0x0270
    echo w2 0x1FFFF800, 0x5AA5
    echo Sleep 100
    echo w2 0x1FFFF802, 0x00FF
    echo Sleep 100
    echo w4 0x40022010, 0x80
    echo Sleep 300
    echo mem32 0x4002201C, 1
    echo r
    echo Sleep 800
    echo mem32 0x4002201C, 1
    echo mem32 0x08000000, 1
    echo qc
)

:: ========== main retry loop ==========
set /a ATTEMPT=0
:retry_loop
set /a ATTEMPT+=1
if %ATTEMPT% GTR %RETRY% goto :all_failed
echo.
echo ========== attempt %ATTEMPT%/%RETRY% ==========
echo *** press RESET on the board NOW (any moment in the next 15 seconds) ***
echo.

%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript jlink_unlock_main.tmp > jlink_unlock_out.tmp 2>&1

call :parse_level
if %UNLOCKED% EQU 1 goto :success
echo [..] attempt %ATTEMPT% failed, retry in 2s
ping -n 3 127.0.0.1 >nul
goto :retry_loop

:success
echo.
echo ============================================================
echo [OK] Flash unlocked! SPC back to 0xA5 (no protection)
echo.
echo WARNING: chip erased - APP/DEVINFO/params LOST!
echo next steps:
echo   1. run download.bat to flash APP (no bootloader: APP starts at 0x08000000)
echo   2. fixture: regenerate + burn DEVINFO (KEY bound to UID)
echo   3. production check: devkey_check mcuid_hex key_hex
echo ============================================================
type jlink_unlock_out.tmp | findstr /i "08000000 4002201C"
del jlink_unlock_main.tmp jlink_unlock_out.tmp 2>nul
exit /b 0

:all_failed
echo.
echo [ERROR] unlock failed after %RETRY% attempts. Check:
echo   1. press reset WHILE the session is running (not before it)
echo   2. probe USB / wiring: if log shows "Connecting to J-Link via USB FAILED",
echo      the probe is not detected at all - check cable/driver
echo   3. last log:
type jlink_unlock_out.tmp
del jlink_unlock_main.tmp jlink_unlock_out.tmp 2>nul
exit /b 1

:: ---------- subroutine: parse OBSTAT lines from log ----------
:: last "4002201C = 0x........" line wins; PLEVEL bits[2:1]: 0=none 2=low 6=high
:parse_level
set "OBSTAT="
for /f "tokens=2 delims== " %%v in ('findstr /i /c:"4002201C" jlink_unlock_out.tmp') do set "OBSTAT=%%v"
if not defined OBSTAT (
    echo [CHK] no OBSTAT in log - connect never succeeded during this session
    set /a UNLOCKED=2
    goto :eof
)
set /a "PLEVEL=OBSTAT & 0x6"
echo [CHK] OBSTAT = %OBSTAT%  (PLEVEL bits = %PLEVEL%, 0=none 2=low 6=high)
if %PLEVEL% EQU 0 (
    set /a UNLOCKED=1
) else (
    set /a UNLOCKED=0
)
goto :eof
