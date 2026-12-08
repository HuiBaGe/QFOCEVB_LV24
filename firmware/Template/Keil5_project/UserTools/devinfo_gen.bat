@echo off
chcp 65001 >nul 2>&1
setlocal enabledelayedexpansion

:: ============================================================================
:: devinfo_gen.bat - 生成 Device Info HEX, Intel HEX, 地址 0x0803E800, 106 字节
::
:: 由 devinfo_gen.exe 生成, 供 download.bat 烧录到 Device Info 区。
:: Device Info 结构: EVID, device_id 12B, device_key 64B, hw_model 16B,
::                   hw_version 8B, CRC16 2B
::
:: 生产时请按实机修改 DEVICE_ID / DEVICE_KEY, 见脚本顶部配置。
:: ============================================================================

:: Switch to script directory
cd /d "%~dp0"

:: ========== Configuration ==========
set DEVINFO_EXE=devinfo_gen.exe
:: 输出文件: download.bat 会把此文件烧录到 0x0803E800
set OUTPUT_HEX=devinfo.hex

:: 设备 ID: 12 字符 (生产时按实机 UID 填写; 默认样例 "ZFOC00000001")
set DEVICE_ID=ZFOC00000001

:: 设备密钥: 64 字节 = 128 hex。前 16 字节为 AES128 密钥, 其余预留。
:: 默认 = "MotorBLKDevKey12" (16B) + 48 字节 0x00。Bootloader/OTA 已移除, KEY 仅用于 APP 侧设备授权校验。
set DEVICE_KEY=4D6F746F72424C4B4465764B65793132000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000

:: ========== 板级型号/版本 (本仓库只保留 ZF_EVB_L24V1) ==========
set BOARD_H=..\..\src\board\ZF_EVB_L24V1.h
if not exist "%BOARD_H%" (
    echo [ERROR] Board header not found: %BOARD_H%
    exit /b 1
)
for /f tokens^=2^ delims^=^" %%a in ('findstr /b /c:"#define PCB_MODEL_STRING " "%BOARD_H%"') do set "PCB_MODEL=%%a"
for /f tokens^=2^ delims^=^" %%a in ('findstr /b /c:"#define PCB_VERSION_STRING " "%BOARD_H%"') do set "PCB_VERSION=%%a"
if not defined PCB_MODEL (
    echo [ERROR] Failed to parse PCB_MODEL_STRING from %BOARD_H%
    exit /b 1
)

echo [0] Board   : %PCB_MODEL% v%PCB_VERSION%
echo [0] DevInfo : ID=%DEVICE_ID%  ->  %OUTPUT_HEX%

:: ========== 生成 DevInfo HEX ==========
"%DEVINFO_EXE%" "%DEVICE_ID%" "%DEVICE_KEY%" -o "%OUTPUT_HEX%" -m "%PCB_MODEL%" -v "V%PCB_VERSION%"
if errorlevel 1 (
    echo [ERROR] %DEVINFO_EXE% failed
    exit /b 1
)
if not exist "%OUTPUT_HEX%" (
    echo [ERROR] %OUTPUT_HEX% not generated
    exit /b 1
)
echo [OK] DevInfo HEX generated: %OUTPUT_HEX%
exit /b 0
