@echo off
chcp 65001 >nul 2>&1
setlocal enabledelayedexpansion

:: ============================================================================
:: zfoc_bin_gain.bat - App 固件 HEX 合成 (板级/版本解析 + CRC/MD5 填充 + 命名)
::
:: 功能 (从原 download.bat 拆出, 逻辑不变):
::   1. 板级头文件固定为 ZF_EVB_L24V1 (单一板级支持)
::   2. 解析 PCB_MODEL / PCB_VERSION / FW_MAJOR / FW_MINOR / GIT_HASH
::   3. 合成输出文件名: app_foc_HW_<model><hwver>_SW<fwver>_GIT<githash>.hex
::   4. hex_crc_fill.exe 向 APP_INFO 填 firmware_sign(MD5) + firmware_size
::
:: 输出:
::   - 合成后的 HEX 文件 (本目录)
::   - 文件名写入 %BIN_NAME_FILE% (供 download.bat 读取)
::
:: 可单独运行 (仅合成不烧录), 也可被 download.bat 调用。
:: ============================================================================

:: Switch to script directory
cd /d "%~dp0"

:: ========== Configuration ==========
set INPUT_HEX=..\output\Project.hex
:: Header files (for version info parsing)
set APP_SETUP_H=..\..\foc\app_setup.h
set APP_DEV_H=..\..\src\app_dev.h
set APP_GIT_HASH_H=app_git_hash.h
:: 输出 HEX 文件名暂存文件 (download.bat 从这里取合成结果)
set BIN_NAME_FILE=zfoc_bin_name.tmp
:: CLEAN_OLD_HEX: true = 合成成功后删除本目录历史版本 app_foc_HW_*.hex (仅保留本次产物);
::                false = 保留所有历史版本 (默认, 发布产物留档)
set CLEAN_OLD_HEX=false
:: ====================================

:: 清理上次运行残留的过程文件 (含异常中断残留; 本次产物在结束时重新生成)
del "%BIN_NAME_FILE%" 2>nul
del jlink_script.tmp jlink_output.tmp 2>nul

:: ========== Board header ==========
:: 本仓库只保留 ZF_EVB_L24V1 单一板级支持 (GD32F303, 无片上比较器)
set BOARD_H=..\..\src\board\ZF_EVB_L24V1.h
if not exist "%BOARD_H%" (
    echo [ERROR] Board header not found: %BOARD_H%
    exit /b 1
)
echo [0] Board header: %BOARD_H%

:: ========== Parse version info from headers ==========
echo [0] Parsing version info from headers ...

:: PCB_MODEL_STRING  (quoted, e.g. "ZFOC_LV33")  -> 取引号内内容 (板级头文件)
for /f tokens^=2^ delims^=^" %%a in ('findstr /b /c:"#define PCB_MODEL_STRING " "%BOARD_H%"') do set "PCB_MODEL=%%a"
:: PCB_VERSION_STRING (quoted, e.g. "1.0")       -> 取引号内内容 (板级头文件)
for /f tokens^=2^ delims^=^" %%a in ('findstr /b /c:"#define PCB_VERSION_STRING " "%BOARD_H%"') do set "PCB_VERSION=%%a"
:: FIRMWARE_MAJOR_VERSION (e.g. 1)
for /f "tokens=3" %%a in ('findstr /b /c:"#define FIRMWARE_MAJOR_VERSION " "%APP_SETUP_H%"') do set "FW_MAJOR=%%a"
:: FIRMWARE_MINOR_VERSION (e.g. 1)
for /f "tokens=3" %%a in ('findstr /b /c:"#define FIRMWARE_MINOR_VERSION " "%APP_SETUP_H%"') do set "FW_MINOR=%%a"
:: APP_GIT_HASH (e.g. 0x7fdc4592U)
for /f "tokens=3" %%a in ('findstr /b /c:"#define APP_GIT_HASH " "%APP_GIT_HASH_H%"') do set "GIT_HASH_RAW=%%a"

:: 去掉 "0x" 前缀和 "U" 后缀
set "GIT_HASH=%GIT_HASH_RAW:~2,-1%"

:: 校验解析结果
if not defined PCB_MODEL (
    echo [ERROR] Failed to parse PCB_MODEL_STRING from %BOARD_H%
    exit /b 1
)
if not defined PCB_VERSION (
    echo [ERROR] Failed to parse PCB_VERSION_STRING from %BOARD_H%
    exit /b 1
)
if not defined FW_MAJOR (
    echo [ERROR] Failed to parse FIRMWARE_MAJOR_VERSION from %APP_SETUP_H%
    exit /b 1
)
if not defined FW_MINOR (
    echo [ERROR] Failed to parse FIRMWARE_MINOR_VERSION from %APP_SETUP_H%
    exit /b 1
)
if not defined GIT_HASH (
    echo [ERROR] Failed to parse APP_GIT_HASH from %APP_GIT_HASH_H%
    exit /b 1
)

:: 组合版本字符串
set "HW_VERSION=%PCB_MODEL%%PCB_VERSION%"
set "FW_VERSION=%FW_MAJOR%.%FW_MINOR%"

:: 输出文件名: app_foc_HW_<model>_<hwver>_SW<fwver>_GIT<githash>.hex
set "OUTPUT_HEX=app_foc_HW_%HW_VERSION%_SW%FW_VERSION%_GIT%GIT_HASH%.hex"

echo     HW_VERSION   = %HW_VERSION%
echo     FW_VERSION   = %FW_VERSION%
echo     GIT_HASH     = %GIT_HASH%
echo     OUTPUT_HEX   = %OUTPUT_HEX%
:: =====================================================

:: Check input file
if not exist "%INPUT_HEX%" (
    echo [ERROR] Input HEX not found: %INPUT_HEX%
    exit /b 1
)

:: Add CRC/MD5 (APP_INFO.firmware_sign + firmware_size)
echo [1] Processing HEX (add CRC) ...
.\hex_crc_fill.exe "%INPUT_HEX%" "%OUTPUT_HEX%"
if errorlevel 1 (
    echo [ERROR] hex_crc_fill.exe failed
    exit /b 1
)
if not exist "%OUTPUT_HEX%" (
    echo [ERROR] Output file not generated: %OUTPUT_HEX%
    exit /b 1
)
echo [OK] CRC processed

:: 输出文件名供 download.bat 使用 (call 的环境变量不回传, 走文件)
echo %OUTPUT_HEX%>"%BIN_NAME_FILE%"

:: 可选: 清理历史版本 HEX (仅保留本次产物)
if /i "%CLEAN_OLD_HEX%"=="true" (
    for %%f in (app_foc_HW_*.hex) do if /i not "%%f"=="!OUTPUT_HEX!" del "%%f"
)

echo [OK] HEX generated: %OUTPUT_HEX%
exit /b 0
