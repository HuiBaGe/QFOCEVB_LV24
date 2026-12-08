@echo off
chcp 65001 >nul 2>&1
setlocal enabledelayedexpansion

:: Switch to script directory
cd /d "%~dp0"

:: ========== Configuration ==========
set JLINK_DEVICE=GD32F303CB
set JLINK_IF=SWD
set JLINK_SPEED=4000
set JLINK_EXE="C:\Program Files (x86)\SEGGER\JLink\JLink.exe"

:: GD32F3x0 factory registers (read-only, word access only)
set UID_ADDR_0=0x1FFFF7E8   &:: UNIQUE_ID[31:0]
set UID_ADDR_1=0x1FFFF7EC   &:: UNIQUE_ID[63:32]
set UID_ADDR_2=0x1FFFF7F0   &:: UNIQUE_ID[95:64]
set DENSITY_ADDR=0x1FFFF7E0 &:: [31:16]=SRAM_DENSITY(KB) [15:0]=FLASH_DENSITY(KB)
set FMC_PID_ADDR=0x40022100 &:: FMC base(0x40022000) + 0x100, Product ID
set OB_ADDR=0x1FFFF800      &:: Option bytes base (4 words = 16 bytes)
:: ====================================

:: Check J-Link exists
if not exist %JLINK_EXE% (
    echo [ERROR] J-Link not found: %JLINK_EXE%
    pause
    exit /b 1
)

set OVERALL_RET=0

call :ReadChipID
if errorlevel 1 set OVERALL_RET=1

call :ReadMemDensity
if errorlevel 1 set OVERALL_RET=1

call :ReadProductID
if errorlevel 1 set OVERALL_RET=1

call :ReadOptionBytes
if errorlevel 1 set OVERALL_RET=1

echo.
echo ============================================
if "%OVERALL_RET%"=="0" (echo  All reads completed successfully) else (echo  Finished with some errors)
echo ============================================
echo.
echo Press any key to exit...
pause >nul
exit /b %OVERALL_RET%


:: ============================================
:: Function: ReadChipID
:: Reads 96-bit unique device ID (3 words) via J-Link.
:: Output vars: UID0, UID1, UID2
:: ============================================
:ReadChipID
set JL_SCRIPT=rd_uid.tmp
set JL_OUT=rd_uid.out

echo [INFO] Reading Chip Unique ID ...
(
    echo mem32 %UID_ADDR_0%, 3
    echo exit
) > "%JL_SCRIPT%"

%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript "%JL_SCRIPT%" > "%JL_OUT%" 2>&1
if errorlevel 1 (
    echo [ERROR] J-Link failed for ReadChipID
    del "%JL_SCRIPT%" "%JL_OUT%" 2>nul
    exit /b 1
)

set UID0=& set UID1=& set UID2=
for /f "tokens=3,4,5" %%a in ('findstr /i /c:"1FFFF7AC" "%JL_OUT%"') do (
    set UID0=%%a
    set UID1=%%b
    set UID2=%%c
)
del "%JL_SCRIPT%" "%JL_OUT%" 2>nul

if "!UID0!"=="" (
    echo [ERROR] Failed to parse UID
    exit /b 1
)

echo.
echo ============================================
echo  Chip Unique ID (96-bit)
echo ============================================
echo  UNIQUE_ID[31:0]   @ %UID_ADDR_0% : 0x!UID0!
echo  UNIQUE_ID[63:32]  @ %UID_ADDR_1% : 0x!UID1!
echo  UNIQUE_ID[95:64]  @ %UID_ADDR_2% : 0x!UID2!
echo --------------------------------------------
echo  Full UID : 0x!UID2! !UID1! !UID0!
echo ============================================
exit /b 0


:: ============================================
:: Function: ReadMemDensity
:: Reads flash & SRAM density from 0x1FFFF7E0.
:: [31:16]=SRAM_DENSITY(KB)  [15:0]=FLASH_DENSITY(KB)
:: Output vars: FLASH_KB, SRAM_KB
:: ============================================
:ReadMemDensity
set JL_SCRIPT=rd_den.tmp
set JL_OUT=rd_den.out

echo [INFO] Reading Flash / SRAM density ...
(
    echo mem32 %DENSITY_ADDR%, 1
    echo exit
) > "%JL_SCRIPT%"

%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript "%JL_SCRIPT%" > "%JL_OUT%" 2>&1
if errorlevel 1 (
    echo [ERROR] J-Link failed for ReadMemDensity
    del "%JL_SCRIPT%" "%JL_OUT%" 2>nul
    exit /b 1
)

set DVAL=
for /f "tokens=3" %%a in ('findstr /i /c:"1FFFF7E0" "%JL_OUT%"') do set DVAL=%%a
del "%JL_SCRIPT%" "%JL_OUT%" 2>nul

if "!DVAL!"=="" (
    echo [ERROR] Failed to parse memory density
    exit /b 1
)

:: 8-hex-digit word: [0..3]=SRAM hex, [4..7]=Flash hex
set SRAM_HEX=!DVAL:~0,4!
set FLASH_HEX=!DVAL:~4,4!
set /a SRAM_KB=0x!SRAM_HEX!
set /a FLASH_KB=0x!FLASH_HEX!

echo.
echo ============================================
echo  Memory Density  @ %DENSITY_ADDR%  = 0x!DVAL!
echo ============================================
echo  Flash : !FLASH_KB! KB  ^(!FLASH_KB!*1024 = !FLASH_HEX! hex^)
echo  SRAM  : !SRAM_KB! KB   ^(!SRAM_KB!*1024 = !SRAM_HEX! hex^)
echo ============================================
exit /b 0


:: ============================================
:: Function: ReadProductID
:: Reads FMC product ID from 0x40022100.
:: Output var: PID_VAL
:: ============================================
:ReadProductID
set JL_SCRIPT=rd_pid.tmp
set JL_OUT=rd_pid.out

echo [INFO] Reading FMC Product ID ...
(
    echo mem32 %FMC_PID_ADDR%, 1
    echo exit
) > "%JL_SCRIPT%"

%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript "%JL_SCRIPT%" > "%JL_OUT%" 2>&1
if errorlevel 1 (
    echo [ERROR] J-Link failed for ReadProductID
    del "%JL_SCRIPT%" "%JL_OUT%" 2>nul
    exit /b 1
)

set PID_VAL=
for /f "tokens=3" %%a in ('findstr /i /c:"40022100" "%JL_OUT%"') do set PID_VAL=%%a
del "%JL_SCRIPT%" "%JL_OUT%" 2>nul

if "!PID_VAL!"=="" (
    echo [ERROR] Failed to parse FMC_PID
    exit /b 1
)

echo.
echo ============================================
echo  FMC Product ID @ %FMC_PID_ADDR% = 0x!PID_VAL!
echo ============================================
exit /b 0


:: ============================================
:: Function: ReadOptionBytes
:: Reads 4 words of option bytes from 0x1FFFF800.
:: Output vars: OB0, OB1, OB2, OB3
:: ============================================
:ReadOptionBytes
set JL_SCRIPT=rd_ob.tmp
set JL_OUT=rd_ob.out

echo [INFO] Reading Option Bytes ...
(
    echo mem32 %OB_ADDR%, 4
    echo exit
) > "%JL_SCRIPT%"

%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript "%JL_SCRIPT%" > "%JL_OUT%" 2>&1
if errorlevel 1 (
    echo [ERROR] J-Link failed for ReadOptionBytes
    del "%JL_SCRIPT%" "%JL_OUT%" 2>nul
    exit /b 1
)

set OB0=& set OB1=& set OB2=& set OB3=
for /f "tokens=3,4,5,6" %%a in ('findstr /i /c:"1FFFF800" "%JL_OUT%"') do (
    set OB0=%%a
    set OB1=%%b
    set OB2=%%c
    set OB3=%%d
)
del "%JL_SCRIPT%" "%JL_OUT%" 2>nul

if "!OB0!"=="" (
    echo [ERROR] Failed to parse option bytes
    exit /b 1
)

:: Interpret read-protect: low byte of OB0, 0xA5 = unprotected
set RDP_BYTE=!OB0:~6,2!
set RDP_STAT=UNKNOWN
if /i "!RDP_BYTE!"=="A5" set RDP_STAT=Unprotected (level 0)
if /i not "!RDP_BYTE!"=="A5" set RDP_STAT=Protected (level 1/2)

echo.
echo ============================================
echo  Option Bytes @ %OB_ADDR%
echo ============================================
echo  [0] 0x!OB0!   ^(RDP+USER^)  RDP=0x!RDP_BYTE! :: !RDP_STAT!
echo  [1] 0x!OB1!   ^(DATA^)
echo  [2] 0x!OB2!   ^(WRP0/1^)
echo  [3] 0x!OB3!   ^(WRP2/3^)
echo ============================================
exit /b 0
