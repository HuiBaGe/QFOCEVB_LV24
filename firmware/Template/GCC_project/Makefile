###############################################################################
# GD32F303RC 无感 FOC - arm-none-eabi-gcc 构建脚本
#
# 取代 Keil5_project/Project.uvprojx (target: GD32F303_FOC)。
# 源文件 / 头文件路径 / 宏定义 与 Keil 工程一致, 固件源码不改;
# GCC 专用的文件只有本目录下的 startup_gd32f30x_hd.S (启动文件)、syscalls.c (系统调用) 和 gd32f303rc.ld (链接脚本)。
#
# 用法:
#   make  (或 build.bat)  编译 -> build/Project.elf / .hex / .bin / .map / .jscope.txt
#   make clean            删除 build/
#   make flash            编译 + J-Link 下载 (调用 download.bat)
#   make OPT=-O1          临时指定优化等级 (默认见下方 OPT)
#   make LTO=0            关闭链接期优化 (默认开, 对应 Keil 的 v6Lto=1)
#
# 输出 (build/):
#   Project.elf          带符号表和 DWARF 调试信息, 不裁剪。J-Scope / GDB 看变量用它 (不是 hex / bin)
#   Project.hex          Intel HEX, 起始地址 0x08000000
#   Project.bin          原始二进制, 同一个镜像, 起始地址 0x08000000
#   Project.map          链接映射表 (含交叉引用表)
#   Project.jscope.txt   J-Scope 能看的全部 RAM 变量: 地址 / 偏移 / 大小 / 类型 / 结构体成员。
#                        编译结束时在屏幕上打印顶层变量, 完整的表写在这个文件里
#
# 与 Keil 编译选项的对应关系写在下面各个变量的上一行。详细说明见 README.md。
#
#
# Windows: make 在 PATH 里找得到 sh.exe 就用 sh, 否则用 cmd.exe, 两种都能编译
#         (Git Bash / cmd / 双击 build.bat 行为一致); Linux / macOS 用 sh。
# 注意: make 里行尾注释前面的空格属于变量值 ("X := a   # 注释" 的值是 "a   "), 会让路径拆成两个词、
#       让 ifeq 比较失败 (LTO 被悄悄关掉)。所以变量赋值的注释一律写在上一行。
###############################################################################

TARGET    := Project
BUILD_DIR := build
LDSCRIPT  := gd32f303rc.ld

# ---------------------------------------------------------------- 工具链
# 从 PATH 里找; 也可以指定 "目录 + 前缀":  make TOOLCHAIN="C:/gcc/bin/arm-none-eabi-"
TOOLCHAIN ?= arm-none-eabi-
CC      := $(TOOLCHAIN)gcc
READELF := $(TOOLCHAIN)readelf
OBJCOPY := $(TOOLCHAIN)objcopy
SIZE    := $(TOOLCHAIN)size
# python 只有生成 Project.jscope.txt 用到; 没有 python 也能编译, 只是不出清单
PYTHON  ?= python

# ---------------------------------------------------------------- 目录 (相对本目录)
# TOP: Template/, 应用层源码
TOP := ..
# 厂商固件库
FW := $(TOP)/../Firmware

# ---------------------------------------------------------------- 源文件
# 与 Keil 工程的 Groups 一一对应 (Application / Board / FOC / CMSIS / Peripherals), 最后是 GCC 专用文件
C_SOURCES := \
  $(TOP)/main.c \
  $(TOP)/gd32f30x_it.c \
  $(TOP)/app/app.c \
  $(TOP)/app/speed_pot.c \
  $(TOP)/app/app_dev.c \
  $(TOP)/app/app_request.c \
  $(TOP)/app/systime.c \
  $(TOP)/systick.c \
  $(TOP)/src/board/ZF_EVB_L24V1.c \
  $(TOP)/src/board/adcMeas.c \
  $(TOP)/src/encoder/kth5502.c \
  $(TOP)/src/encoder/kth5502_bus.c \
  $(TOP)/foc/motor_ctrl.c \
  $(TOP)/foc/foc_enc.c \
  $(TOP)/foc/foc_enc_calib.c \
  $(TOP)/foc/foc_svpwm.c \
  $(TOP)/foc/foc_transform.c \
  $(TOP)/foc/foc_math.c \
  $(TOP)/foc/motorCtrlPwm.c \
  $(FW)/CMSIS/GD/GD32F30x/Source/system_gd32f30x.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_adc.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_dma.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_gpio.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_misc.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_pmu.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_rcu.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_spi.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_timer.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_usart.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_exti.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_i2c.c \
  $(FW)/GD32F30x_standard_peripheral/Source/gd32f30x_fmc.c \
  syscalls.c

ASM_SOURCES := startup_gd32f30x_hd.S

# 目标文件平铺在 build/ 里, 所以源文件名不能重复 (否则 .o 互相覆盖)
BASENAMES := $(notdir $(C_SOURCES) $(ASM_SOURCES))
N_SOURCES := $(words $(BASENAMES))
N_UNIQUE  := $(words $(sort $(BASENAMES)))
ifneq ($(N_UNIQUE),$(N_SOURCES))
  $(error source file names are not unique - object files in $(BUILD_DIR) would overwrite each other)
endif
OBJECTS := $(addprefix $(BUILD_DIR)/,$(notdir $(C_SOURCES:.c=.o) $(ASM_SOURCES:.S=.o)))
DEPS    := $(OBJECTS:.o=.d)

vpath %.c $(sort $(dir $(C_SOURCES)))
vpath %.S $(sort $(dir $(ASM_SOURCES)))

# ---------------------------------------------------------------- 编译选项 (对应 Project.uvprojx)
# Cpu: CPUTYPE("Cortex-M4") FPU2 -> Cortex-M4 单精度 FPU, 硬浮点 ABI
MCU := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
# Define
C_DEFS := -DUSE_STDPERIPH_DRIVER -DGD32F30X_HD
# IncludePath
C_INCLUDES := -I$(FW)/CMSIS \
              -I$(FW)/CMSIS/GD/GD32F30x/Include \
              -I$(FW)/GD32F30x_standard_peripheral/Include \
              -I$(TOP) \
              -I$(TOP)/app \
              -I$(TOP)/foc \
              -I$(TOP)/src/board \
              -I$(TOP)/src/encoder
# Optim = 2 是 -O1 (另加 oTime 时间优先)。这里默认 -O2: 中断里是浮点控制环, -O2 更快也更小。
# 实测 (电流环中断 TIMER0_UP_IRQHandler 能走到的代码): -O2 + LTO 约 1350 条指令, -O1 + LTO 约 1700 条,
# 不开 LTO 约 1800 条; text 段 17.5 KB / 18.1 KB / 19.7 KB。要和 Keil 的选项一样用 make OPT=-O1
OPT ?= -O2
# v6Lto = 1: 链接期优化 (跨文件内联, 去掉没用到的函数和变量)
LTO ?= 1
# DebugInformation = 1 -> -g。调试信息用 DWARF 4 而不是 GCC 12 默认的 DWARF 5:
# J-Scope 6.x 这类较老的工具读不了 DWARF 5。编译和链接两个阶段都要带 (见 LDFLAGS)
DEBUG := -g -gdwarf-4

# -std=gnu99                  : v6Lang = 3 (c99)
# -ffp-contract=off           : 不把乘加合并成 FMA 指令, 每一步浮点都按 C 语义舍入。
#                               和算法验证时用的上位机仿真、以及 GD32F3x0 工程的 GCC 构建一致
# -ffunction-sections/-fdata-sections + --gc-sections : 每个函数 / 变量单独成节, 裁掉没用到的
#                               (对应 OneElfS = 1 和 armlink 默认的段回收)。
#                               被代码引用的全局变量不会被裁; 没有 volatile 的"只写"变量可能被编译器优化掉
# -Wall -Wextra               : wLevel = 2 (所有告警)
CFLAGS := $(MCU) $(C_DEFS) $(C_INCLUDES) $(OPT) $(DEBUG) -std=gnu99 -ffp-contract=off \
          -ffunction-sections -fdata-sections -Wall -Wextra -MMD -MP

# -nostartfiles               : 不链接 crt0.o。它带另一套启动入口 _start, 还会把 exit / stdio 拖进镜像;
#                               本工程用 startup_gd32f30x_hd.S 的 Reset_Handler
# --specs=nano.specs          : newlib-nano (uMicroLIB = 0, 用 C 库而不是 MicroLIB)
# --specs=nosys.specs         : 固件用不到的系统调用给空实现; _write 等在 syscalls.c 里
# -g -gdwarf-4 (链接阶段)     : 开了 LTO 时, C 代码的调试信息是链接阶段才生成的。链接不显式指定,
#                               位置列表会按 DWARF 5 写出, 和编译单元的 DWARF 4 头对不上, J-Scope 加载出错
LDFLAGS := $(MCU) $(OPT) $(DEBUG) -T$(LDSCRIPT) -nostartfiles \
           --specs=nano.specs --specs=nosys.specs \
           -Wl,--gc-sections -Wl,--print-memory-usage \
           -Wl,-Map=$(BUILD_DIR)/$(TARGET).map -Wl,--cref

ifeq ($(LTO),1)
  CFLAGS  += -flto
  LDFLAGS += -flto
endif

# __libc_init_array() 要调用 _init / _fini, 这两个函数在 crti.o / crtn.o 里: 不链接 crt0.o 时要单独带上
CRT_BEGIN := $(shell $(CC) $(MCU) -print-file-name=crti.o)
CRT_END   := $(shell $(CC) $(MCU) -print-file-name=crtn.o)

ELF         := $(BUILD_DIR)/$(TARGET).elf
HEX         := $(BUILD_DIR)/$(TARGET).hex
BIN         := $(BUILD_DIR)/$(TARGET).bin
JSCOPE_LIST := $(BUILD_DIR)/$(TARGET).jscope.txt

# ---------------------------------------------------------------- make 用哪个命令解释器执行配方
# Windows 上 GNU make 在 PATH 里找得到 sh.exe 就用 sh, 否则用 cmd.exe; 两种情况下 $(SHELL) 都显示 sh.exe,
# 所以直接问解释器: cmd.exe 会把 %COMSPEC% 展开成路径, sh 原样输出。
ifeq ($(OS),Windows_NT)
  COMSPEC_PROBE := $(shell echo %COMSPEC%)
  ifeq ($(COMSPEC_PROBE),%COMSPEC%)
    HOST_SH := posix
  else
    HOST_SH := cmd
  endif
else
  HOST_SH := posix
endif

ifeq ($(HOST_SH),posix)
  MAKE_DIR = mkdir -p $(BUILD_DIR)
  RM_DIR   = rm -rf $(BUILD_DIR)
  # Git Bash 里 "cmd /c" 的 /c 会被当成路径改写, 要写成 //c; sh 再把 //c 还原成 /c。
  # download.bat 必须加引号: 不带引号 / 不带 && 的"简单"配方行, mingw32-make 不经过 sh 而是直接启动 cmd,
  # //c 原样传过去 (cmd 不认), cmd 进入交互模式后立刻退出, 没有下载却返回成功
  RUN_BAT  = cmd //c "download.bat"
else
  MAKE_DIR = if not exist "$(BUILD_DIR)" mkdir "$(BUILD_DIR)"
  RM_DIR   = rmdir /s /q $(BUILD_DIR)
  RUN_BAT  = download.bat
endif

# Project.jscope.txt 需要 python; 没有时编译照常成功, 只是不出清单
HAVE_PYTHON := $(strip $(shell $(PYTHON) -c "print(1)"))

# 编译 / 链接选项变化时自动全量重编 (Keil 的 .dep 文件起同样作用): 全部选项写进 build/.build-flags,
# 和上次不同就重写这个文件, 所有目标文件依赖它, 于是全部过期。
# $(file ...) 是 make 自己读写文件, 不经过 shell; 需要 GNU make 4.0 以上
FLAGS_FILE := $(BUILD_DIR)/.build-flags
FLAGS_TEXT := $(CC) $(CFLAGS) | $(LDFLAGS) | $(CRT_BEGIN) $(CRT_END)
OLD_FLAGS  := $(file <$(FLAGS_FILE))
.PHONY: FORCE
FORCE:

ifneq ($(FLAGS_TEXT),$(OLD_FLAGS))
$(FLAGS_FILE): FORCE | $(BUILD_DIR)
	$(file >$@,$(FLAGS_TEXT))
	@echo build flags changed or first build: rebuilding everything
else
$(FLAGS_FILE): | $(BUILD_DIR)
endif

.DELETE_ON_ERROR:

.PHONY: all clean flash
.DEFAULT_GOAL := all

all: $(HEX) $(BIN) $(JSCOPE_LIST)
	@echo J-Scope / GDB : $(ELF)
	@echo flash image   : $(HEX)  $(BIN)

flash: all
	$(RUN_BAT)

# ---- 编译
$(BUILD_DIR):
	$(MAKE_DIR)

$(OBJECTS): $(FLAGS_FILE)

# syscalls.o 不参与链接期优化: 开 LTO 时, 只被非 LTO 的 newlib (libg_nano.a / libnosys.a) 引用的符号
# (_write / _read / _close ...) 会被 LTO 丢弃, 一旦固件里用了 printf 等库函数, 链接就报
# "undefined reference to `_write'"。这几个函数只是薄封装, 不需要跨文件内联 | syscalls.o is built without LTO
$(BUILD_DIR)/syscalls.o: CFLAGS := $(filter-out -flto,$(CFLAGS))

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	@echo CC  $<
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.S | $(BUILD_DIR)
	@echo AS  $<
	$(CC) -c $(MCU) $(DEBUG) $< -o $@

# ---- 链接
$(ELF): $(OBJECTS) $(LDSCRIPT) $(MAKEFILE_LIST) | $(BUILD_DIR)
	@echo LD  $(ELF)
	$(CC) $(CRT_BEGIN) $(OBJECTS) $(LDFLAGS) $(CRT_END) -lm -o $@
	$(SIZE) $(ELF)

# ---- 烧录文件 (从同一个 ELF 生成, 内容相同)
$(HEX): $(ELF)
	$(OBJCOPY) -O ihex $< $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

# ---- J-Scope 变量清单: 屏幕上打印顶层变量, 带结构体成员的完整表写进文件
ifeq ($(HAVE_PYTHON),1)
$(JSCOPE_LIST): $(ELF)
	$(PYTHON) tools/jscope_symbols.py --readelf "$(READELF)" --elf $(ELF) --out $@
else
$(JSCOPE_LIST): $(ELF)
	@echo note: python not found, $(JSCOPE_LIST) skipped
endif

clean:
	-$(RM_DIR)

-include $(DEPS)
