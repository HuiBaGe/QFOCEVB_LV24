#!/bin/sh
# =============================================================================
# download.sh - 用 J-Link (SWD) 烧录 build/Project.hex, 烧完复位运行。
#
# download.bat 的 macOS / Linux 版, 步骤相同:
#
#   make                              编译 -> build/Project.hex / .bin / .elf
#   ./download.sh  (或 make flash)    烧录 build/Project.hex
#
#   [1] 检查 build/Project.hex
#   [2] 生成 J-Link 脚本: 复位停机 -> 擦除 App 区 -> 烧录 HEX -> 复位运行
#   [3] 运行 J-Link Commander (输出实时显示), 检查它的退出码
#
# 镜像: build/Project.hex (起始地址 0x08000000, 无 bootloader)。Keil 编出的 HEX 同样能烧:
#       HEX=../Keil5_project/output/Project.hex ./download.sh
# 擦除范围 (仅 App 代码区): 0x08000000 .. 0x0803DFFF (248 KB, 124 页), 与 Keil 的脚本相同。
#   J-Link 的写法是 "erase <起始地址>, <结束地址>": 第 2 个参数是结束地址。
#   不动: APP_INFO (0x0803E000) / DeviceInfo (0x0803E800) / 保留页 (0x0803F000)
#         / MotorParams (0x0803F800)
#   ERASE_APP=false 跳过整区擦除, 这时 J-Link 只擦镜像覆盖的页。
#
# 这里不烧 .bin: 它给需要原始二进制的工具用 (加载地址 0x08000000)。
#
# 试运行 (只打印 J-Link 脚本, 不擦不烧):
#   DRY_RUN=true ./download.sh
#
# 环境变量 (都可以不设):
#   HEX        要烧录的 HEX。相对路径按本脚本所在目录算, 默认 build/Project.hex
#   ERASE_APP  true / false, 默认 true
#   DRY_RUN    true / false, 默认 false
#   JLINK_EXE  J-Link Commander 的路径; 不设时按下面 "找 J-Link" 的顺序找
#
# 注意: 换行必须是 LF。有 CR 的话 sh 会把 "\r" 当成命令的一部分, 脚本跑不起来。
# =============================================================================

cd "$(dirname "$0")" || exit 1

# ========== 配置 ==========
HEX="${HEX:-build/Project.hex}"
# ERASE_APP: true = 烧录前擦除 App 区 (镜像之外的旧代码一并清掉)
ERASE_APP="${ERASE_APP:-true}"
ERASE_ADDR=0x08000000
ERASE_END=0x0803DFFF

JLINK_DEVICE=GD32F303RC
JLINK_IF=SWD
JLINK_SPEED=4000
# DRY_RUN: true = 只打印 J-Link 脚本, 不擦不烧
DRY_RUN="${DRY_RUN:-false}"
JLINK_SCRIPT=jlink_script.tmp

# 与 true 比较: 不分大小写, 忽略空白
is_true() {
    case "$(printf '%s' "$1" | tr -d '[:space:]')" in
    [Tt][Rr][Uu][Ee]) return 0 ;;
    esac
    return 1
}

fail() {
    echo "[ERROR] download failed"
    exit 1
}

# 结束时删除过程文件 (Ctrl-C 中断时也删)
trap 'rm -f "$JLINK_SCRIPT"' EXIT
trap 'exit 1' INT TERM

# ========== [1] 镜像 ==========
if [ ! -f "$HEX" ]; then
    echo "[ERROR] image not found: $HEX  -- run make first"
    fail
fi
echo "[OK] image: $HEX"

# ========== 找 J-Link ==========
# macOS / Linux 上 J-Link Commander 的可执行文件叫 JLinkExe (Windows 是 JLink.exe)。
# 顺序: PATH -> SEGGER 默认安装目录 -> 本机的其他版本目录 (JLink_V998 ...), 版本号大的优先。
# 不要按 "JLink" 这个名字找: macOS 上 /usr/bin/JLink 是 JDK 的工具。
JLINK_SEGGER=/Applications/SEGGER/JLink/JLinkExe
if [ -z "$JLINK_EXE" ]; then
    JLINK_EXE=$(command -v JLinkExe 2>/dev/null)
    if [ -z "$JLINK_EXE" ] && [ -x "$JLINK_SEGGER" ]; then
        JLINK_EXE=$JLINK_SEGGER
    fi
    if [ -z "$JLINK_EXE" ]; then
        for d in /Applications/SEGGER/JLink* "$HOME/Applications/SEGGER/JLink"* /opt/SEGGER/JLink*; do
            [ -x "$d/JLinkExe" ] && JLINK_EXE=$d/JLinkExe
        done
    fi
fi
if [ -z "$JLINK_EXE" ] || [ ! -x "$JLINK_EXE" ]; then
    echo "[ERROR] J-Link Commander not found:"
    echo "       JLinkExe in PATH"
    echo "       $JLINK_SEGGER"
    echo "       /Applications/SEGGER/JLink*/JLinkExe"
    fail
fi

# ========== [2] 生成 J-Link 脚本 ==========
echo "[2] J-Link script: erase App region $ERASE_ADDR ~ $ERASE_END, loadfile, reset, run"
{
    echo r
    echo h
    if is_true "$ERASE_APP"; then echo "erase $ERASE_ADDR, $ERASE_END"; fi
    echo "loadfile $HEX"
    echo r
    echo g
    echo exit
} > "$JLINK_SCRIPT"

if is_true "$DRY_RUN"; then
    echo "[DRY_RUN] J-Link would be invoked with:"
    echo "    $JLINK_EXE -device $JLINK_DEVICE -if $JLINK_IF -speed $JLINK_SPEED -AutoConnect 1 -ExitOnError 1 -CommandFile $JLINK_SCRIPT"
    echo "---- $JLINK_SCRIPT ----"
    cat "$JLINK_SCRIPT"
    echo "-----------------------"
    exit 0
fi

# ========== [3] 擦除 + 烧录 ==========
# J-Link 的输出直接写到终端, 不重定向: 重定向以后 J-Link 要到退出才有输出,
# 调试器卡住或弹出对话框时看起来像是挂死。
# -ExitOnError 1: 第一条失败的命令就停。
echo "[3] Downloading to $JLINK_DEVICE ..."
echo "    J-Link: $JLINK_EXE"
echo "    J-Link output follows. A normal run takes several seconds (region erase + program + verify)."
echo "    If nothing appears: look for a J-Link dialog window, then check probe and target power."
"$JLINK_EXE" -device "$JLINK_DEVICE" -if "$JLINK_IF" -speed "$JLINK_SPEED" \
    -AutoConnect 1 -ExitOnError 1 -CommandFile "$JLINK_SCRIPT"
JLINK_ERROR=$?
if [ "$JLINK_ERROR" -ne 0 ]; then
    echo "[ERROR] J-Link execution failed, error code $JLINK_ERROR - see J-Link output above"
    fail
fi

echo "[OK] downloaded $HEX, target reset and running"
exit 0
