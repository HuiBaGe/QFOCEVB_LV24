@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"
echo [INFO] Current working directory: %CD%

set GIT_EXE="C:\Program Files\Git\bin\git.exe"
set GIT_HASH=00000000
set TMP_FILE=tmp_hash.txt

if not exist %GIT_EXE% (
    echo [ERROR] Git not found at %GIT_EXE%
    goto :generate
)
echo [INFO] Using Git: %GIT_EXE%

rem 检查是否在 Git 仓库中
%GIT_EXE% rev-parse --git-dir >nul 2>nul
if errorlevel 1 (
    echo [ERROR] Not a Git repository - using default.
    goto :generate
)

rem 尝试获取当前 HEAD 的完整提交哈希（40位）
%GIT_EXE% log -1 --format=%%H > %TMP_FILE% 2>nul
set /p FULL_HASH=<%TMP_FILE%
del %TMP_FILE% 2>nul

if "!FULL_HASH!"=="" (
    echo [WARN] No commit on HEAD, trying any branch...
    %GIT_EXE% log -1 --all --format=%%H > %TMP_FILE% 2>nul
    set /p FULL_HASH=<%TMP_FILE%
    del %TMP_FILE% 2>nul
)

if not "!FULL_HASH!"=="" (
    rem 取前8位作为短哈希（对应4字节）
    set GIT_HASH=!FULL_HASH:~0,8!
    echo [INFO] Got commit hash: !GIT_HASH!
) else (
    echo [WARN] No commits found in repository, using default 00000000.
)

:generate
echo [INFO] Generating app_git_hash.h ...

(
echo /**
echo  * @file    app_git_hash.h
echo  * @brief   Auto-generated - DO NOT EDIT
echo  *         Git commit: !GIT_HASH!
echo  */
echo #ifndef __APP_GIT_HASH_H__
echo #define __APP_GIT_HASH_H__
echo.
echo #define APP_GIT_HASH  0x!GIT_HASH!U
echo.
echo #endif /* __APP_GIT_HASH_H__ */
) > app_git_hash.h

echo [INFO] Done. File created with hash !GIT_HASH!.
endlocal