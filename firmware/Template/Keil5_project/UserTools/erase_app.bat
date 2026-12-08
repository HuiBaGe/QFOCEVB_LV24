@echo off
chcp 65001 >nul 2>&1
setlocal enabledelayedexpansion

:: Switch to script directory
cd /d "%~dp0"

:: ========== Configuration ==========
:: Erase APP region ONLY: 0x08000000, size 0x3E000 (248KB, 124 pages; 无 Bootloader)
:: Untouched: DeviceInfo(0x0803E800) / 保留页(0x0803F000) / MotorParams(0x0803F800)
::            APP_INFO(0x0803E000) 不在擦除范围内, 由 download.bat 烧录 HEX 时重写
:: NOTE: J-Flash CLI only supports -erasechip (full chip).
::       Range erase must use J-Link Commander: erase <Addr>, <Size>
set ERASE_ADDR=0x08000000
set ERASE_SIZE=0x3E000
set JLINK_DEVICE=GD32F303CC
set JLINK_IF=SWD
set JLINK_SPEED=4000
@REM set JLINK_EXE="C:\Program Files (x86)\SEGGER\JLink\JLink.exe"
set JLINK_EXE="D:\danny\code\motor\GD\JLink_V700\JLink_V700\JLink.exe"
:: ====================================

:: Check J-Link exists
if not exist %JLINK_EXE% (
    echo [ERROR] J-Link not found: %JLINK_EXE%
    exit /b 1
)

:: 1. Generate J-Link script
set JLINK_SCRIPT=jlink_erase_app.tmp
echo [1] Generating J-Link script (erase %ERASE_ADDR% + %ERASE_SIZE%) ...
(
    echo r
    echo h
    echo erase %ERASE_ADDR%, %ERASE_SIZE%
    echo r
    echo g
    echo exit
) > "%JLINK_SCRIPT%"

:: 2. Erase via J-Link
echo [2] Erasing APP region 0x08000000 ~ 0x0803DFFF (248KB) ...
set JLINK_OUT=jlink_erase_out.tmp
%JLINK_EXE% -device %JLINK_DEVICE% -if %JLINK_IF% -speed %JLINK_SPEED% -autoconnect 1 -CommanderScript "%JLINK_SCRIPT%" > "%JLINK_OUT%" 2>&1
set JLINK_ERROR=%errorlevel%

:: Check JLink return code
if %JLINK_ERROR% neq 0 (
    echo [ERROR] J-Link execution failed, error code %JLINK_ERROR%
    type "%JLINK_OUT%"
    del "%JLINK_SCRIPT%" "%JLINK_OUT%" 2>nul
    exit /b %JLINK_ERROR%
)

:: Additional check for error keywords in output
findstr /i /c:"ERROR" /c:"Failed" /c:"could not" "%JLINK_OUT%" >nul
if %errorlevel% equ 0 (
    echo [ERROR] J-Link reported errors during erase:
    type "%JLINK_OUT%"
    del "%JLINK_SCRIPT%" "%JLINK_OUT%" 2>nul
    exit /b 2
)

:: Show erase related log lines on success
findstr /i /c:"Eras" "%JLINK_OUT%"

:: Cleanup
del "%JLINK_SCRIPT%" "%JLINK_OUT%" 2>nul

echo [OK] APP region erased (0x08000000 ~ 0x0803DFFF, 248KB)
exit /b 0
