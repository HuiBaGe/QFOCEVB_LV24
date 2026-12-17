# GCC 工程（arm-none-eabi-gcc）

Keil 工程 `../Keil5_project/Project.uvprojx`（target：`GD32F303_FOC`）的 GCC 版本。源文件、头文件路径、宏定义与 Keil 工程相同，固件源码不改；GCC 专用的文件都在本目录。两个工程互不影响：Keil 照常编译、下载。

## 目录内容

| 文件 | 作用 |
|---|---|
| `Makefile` | 构建脚本。Windows 下 `cmd.exe`、Git Bash、双击 `build.bat` 行为一致；Linux / macOS 用 `make` |
| `build.bat` | Windows 下的构建入口：找工具链、调 make；`build.bat clean` 清理后全量重编，`build.bat flash` 编译加下载 |
| `download.bat` | 用 J-Link 烧录 `build\Project.hex`（SWD），烧完复位运行 |
| `gd32f303rc.ld` | 链接脚本：Flash 256 KB @ 0x08000000，SRAM 48 KB @ 0x20000000，与 Keil 的 `Project.sct` 划分一致 |
| `startup_gd32f30x_hd.S` | 启动文件。76 项中断向量表与 Keil 的 `startup_gd32f30x_hd.s` 逐项对应，顺序与 `gd32f30x.h` 的中断号一致 |
| `syscalls.c` | newlib 的系统调用。Keil 下 `printf` 经 `fputc()` 发到 USART0；newlib 的 `printf` 走 `_write()`，这里把 `_write()` 接到同一个 `fputc()`。这个文件不用 LTO 编译（见[注意事项](#注意事项)） |
| `tools/jscope_symbols.py` | 从 ELF 读符号表和调试信息，生成 J-Scope 可看变量的清单 `build\Project.jscope.txt` |

## 环境

| 工具 | 要求 | 本机验证过的版本 |
|---|---|---|
| `arm-none-eabi-gcc` | 在 PATH 里，或设环境变量 `GCC_PATH` = 它的 bin 目录 | xPack 12.3.1-1.2 |
| GNU make | `mingw32-make` 或 `make`，**4.0 以上**；在 PATH 里，或设 `MAKE_PATH` | mingw32-make 4.2.1 |
| Python 3 | 可选，只用来生成 `Project.jscope.txt`；没有时编译照常成功 | 3.12 |

## 编译

```
build.bat              编译。也可以直接运行 mingw32-make
build.bat clean        删除 build\ 后全量重编
build.bat flash        编译 + J-Link 下载（调用 download.bat）
build.bat OPT=-O1      临时指定优化等级；LTO=0 关闭链接期优化
```

`make`（`mingw32-make`）的用法相同：`make`、`make clean`、`make flash`、`make OPT=-O1`、`make LTO=0`、`make -j`。编译或链接选项变了会自动全量重编，不用先 clean。

调速电位计可以用编译选项关掉（Git Bash 下验证过）：

```
mingw32-make C_DEFS="-DUSE_STDPERIPH_DRIVER -DGD32F30X_HD -DAPP_SPEED_POT_ENABLE=0"
```

这时电机只受接口和请求信箱控制。改回默认配置时不带 `C_DEFS` 再编译一次即可。

**双击运行时窗口不会一闪而过**：双击 `build.bat` 或 `download.bat`，跑完（成功或报错）以后窗口停住，按回车（或任意键）才关闭，编译输出、J-Link 的输出和报错信息都留得住。在已经打开的 cmd 窗口里键入命令运行时不暂停。

## 输出（`build\`）

| 文件 | 内容 |
|---|---|
| `Project.elf` | **带符号表和 DWARF 调试信息，不裁剪**。J-Scope、GDB 看变量用它，不是 hex / bin |
| `Project.hex` | Intel HEX，起始地址 0x08000000 |
| `Project.bin` | 原始二进制，与 hex 是同一个镜像，起始地址 0x08000000 |
| `Project.map` | 链接映射表，含交叉引用表 |
| `Project.jscope.txt` | J-Scope 能看的全部 RAM 变量：地址、偏移、大小、类型、所在源文件，结构体成员全部展开。编译结束时屏幕上也打印顶层变量 |

## 用 J-Scope 看变量

J-Scope 的 HSS 模式靠 J-Link 周期读内存采样，固件不用改。它从 ELF 文件取变量的地址和类型。

1. `build.bat` 编译。
2. 打开 J-Scope，新建工程（File → New Project）：连接方式选 USB（J-Link 单独连电脑）或 TCP/IP，器件填 `GD32F303RC`，接口 SWD。
3. 在选择文件的页面选 `build\Project.elf`，确定后弹出符号选择对话框（Symbol Selection Dialog）。
4. 对话框里变量按源文件分组（也可以切成按字母顺序）。勾选要看的变量：结构体点“+”展开成员；数组要填下标，一次只能看一个元素。
5. 点工具栏的录制按钮（红点）开始采样，连接会自动建立。

要点：

- **每次重新编译后都要用新的 ELF**。变量地址随编译结果变化，`Project.jscope.txt` 里是本次编译的地址。
- 要看的变量声明成 `volatile`，否则编译器可能只把它放在寄存器里、不写回内存。本工程的运行状态（转速、电流、角度、故障位、各种计数）都已经声明成 `volatile`。
- 调试信息是 DWARF 4（不是 GCC 12 默认的 DWARF 5），J-Scope 6.x、GDB 10 都能读。
- 默认开了 LTO。这时调试信息是链接阶段生成的，J-Scope 的分组可能不按源文件，按名字找变量即可。万一 J-Scope 里看不到变量，用 `build.bat LTO=0` 出一个不开 LTO 的镜像再看（选项变了会自动全量重编，不用先 clean）。

## 烧录

```
build.bat flash                 编译 + 下载
download.bat                    只下载现有的 build\Project.hex
set DRY_RUN=true&& download.bat 只打印 J-Link 脚本，不擦不烧（等号后面不要加空格）
```

- `download.bat` 先擦 App 区 0x08000000 ~ 0x0803DFFF（与 `Keil5_project\UserTools\download.bat` 相同），再烧 hex。DeviceInfo（0x0803E800）、MotorParams（0x0803F800）不动。`set ERASE_APP=false` 可以跳过整区擦除，这时只擦镜像覆盖的页。
- Keil 编出的 hex 也用它烧：`set HEX=..\Keil5_project\output\Project.hex&& download.bat`。
- 用 `Project.bin` 时，加载地址填 0x08000000。
- 烧录时会整区擦除 124 页，比只写镜像慢几秒。

Keil 工程里的发布流程（`zfoc_bin_gain.bat` 签名、`devinfo_gen.bat` 设备信息）在 Keil 工程里本来就是关着的，GCC 工程同样不做，输出的是没有签名的 hex / bin。

## 与 Keil 选项的对应

| Keil（Project.uvprojx） | GCC（Makefile） | 说明 |
|---|---|---|
| CPUTYPE("Cortex-M4") FPU2 | `-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard` | 单精度 FPU，硬浮点 ABI |
| Define | `-DUSE_STDPERIPH_DRIVER -DGD32F30X_HD` | 相同 |
| IncludePath | `-I…` 七个路径 | 相同 |
| Optim = 2，oTime | `-O2`（默认） | Keil 是 `-O1`。GCC 的 `-O2` 编出来更小：有感固件 GCC 约 19KB（text + data 19496 字节），Keil 约 21KB。要一样用 `make OPT=-O1` |
| v6Lto = 1 | `-flto` | 链接期优化 |
| v6Lang = 3（c99） | `-std=gnu99` | 相同 |
| wLevel = 2 | `-Wall -Wextra` | 当前 0 告警 |
| OneElfS = 1 | `-ffunction-sections -fdata-sections` + `--gc-sections` | 每个函数、变量单独成节，裁掉没用到的 |
| ScatterFile = Project.sct | `-T gd32f303rc.ld` | 存储器划分相同 |
| uMicroLIB = 0 | `--specs=nano.specs` | newlib-nano |
| DebugInformation = 1 | `-g -gdwarf-4`（编译和链接都带） | 链接阶段也要带，否则位置列表是 DWARF 5 格式 |
| CreateHexFile = 1 | `objcopy -O ihex`，另加 `-O binary` | |
| 栈 0x400，堆 0x400 | 栈 0x800，堆 0x200（在 `.ld` 里） | 链接时预留，RAM 不够会报错 |

另外加了 `-ffp-contract=off`：不把乘加合并成 FMA 指令，每一步浮点都按 C 语义舍入，和算法验证时的上位机仿真一致。

## 有感 FOC 固件

本工程是有感 FOC 固件：转子位置来自 SPI0 上的 KTH5502 磁编码器（`PA15` / `PB3` / `PB4`），带编码器校准、速度环和位置环。接线、请求信箱和调试步骤见 [`../../docs/zh/firmware.md`](../../docs/zh/firmware.md)。

电机的极对数、编码器方向与零位、相电阻 `MOTOR_RESISTANCE_OHM`、电感 `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` 都是 `foc/foc_config.h` 里的编译期常量，电流环按它们整定（`Kp = L·ωc`、`Ki = R·ωc`）。换电机时先做编码器校准，再把这颗电机的参数填进去，重新编译、烧录。

## 验证情况（2026-12-08，删除顺风观测器和串口调试协议之后重新编译核对）

2026-12-16（当前版本）：

- 全量编译 35 个文件（34 个 C + 启动文件），0 告警，链接 0 告警。Flash 19496 字节（text + data）、RAM 4136 字节。同一份源码 Keil 编出来 0 错误 0 告警，Code + RO-data 20996 字节，RW + ZI 3632 字节。
- 控制部分（电流环、速度环、位置环、编码器校准）与 2026-12-15 上板验证的版本源码相同，只删除了一部分与控制无关的功能代码；两版在宿主机闭环仿真里的输出逐行一致。这一版本身还没有上板运行过。

下面是 2026-12-15 的上板验证记录（在板子上用一颗 4 对极、1 Ω / 1.5 mH 的电机）：

- 全量编译 35 个文件（34 个 C + 启动文件），0 告警，链接 0 告警。Flash 22212 字节（text + data）、RAM 4864 字节。同一份源码 Keil 编出来 0 错误 0 告警，Code + RO-data 25624 字节，RW + ZI 4360 字节。
- Git Bash 下 `mingw32-make` 编译，J-Link 烧录 `build\Project.hex`。上板：上电无故障；编码器 20kHz 读帧，约 20 万帧 0 坏帧；编码器校准得到 4 对极、方向 +1、零位 3.71 rad；±600rpm 和 1000rpm 调速的稳态误差小于 3rpm；定位 5 圈约 0.7 s 到位。
- 关闭调速电位计的配置（`APP_SPEED_POT_ENABLE=0`）同样编译 0 告警，并上板跑过同一组调速、定位测试，结果与默认配置一致。
- `Project.jscope.txt` 列出本次编译的全部 RAM 变量和结构体成员；上板测试里读变量、写请求信箱都靠它。
- `build.bat`（cmd.exe）和 `download.bat` 这次没有重跑，沿用下面的记录。

下面是 2026-12-08 那一版的核对记录：

已经验证（2026-12-08，编译到临时目录，没有动 `build\`）：

- 全量编译 30 个文件（29 个 C + 启动文件），0 告警，链接 0 告警。
- Flash 14572 字节（同一份源码 Keil 编出来是 15316 字节），RAM 3632 字节。
- `Project.jscope.txt` 列出 8 个变量（`g_motor_ctrl`、`g_app_uart`、`g_adc_meas` 等），没有顺风观测器和串口协议的变量。

下面各项是 2026-12-06 那一版核对的，之后构建选项、启动文件、链接脚本都没有改动，这次没有重做：

- `cmd.exe`（经 `build.bat`）和 Git Bash 两种方式都能编译，产出的 `Project.bin` 校验和相同。
- 中断向量表 76 项：每一项等于对应处理函数的地址，顺序与 `gd32f30x.h` 的 HD 中断号枚举、Keil 启动文件一致。
- `Project.hex` 校验和正确、地址连续；`Project.bin` 与 hex 相同，也与 ELF 里的加载镜像相同。
- ELF 的调试信息全部是 DWARF 4；用 2020 年的 GDB（GNU Arm Embedded Toolchain 10.2）能读出变量的地址、类型和成员偏移。
- `Project.jscope.txt` 里结构体大小和核对过的成员偏移与 Keil 构建一致。

**没有验证**：

- 今天这一版 GCC 固件还没有在板子上运行过。使用者烧录过 2026-12-08 早上 07:15 的 GCC 镜像（那一版还带顺风起动和串口调试协议）。`build\` 里如果还是旧镜像，要先重新编译再烧。现在电机由调速电位计控制，串口上没有协议；中断时序和闭环运行都以这一版上板的结果为准，烧录用 `build.bat flash`。
- J-Scope 软件里实际加载 `Project.elf` 没有试过，只按 J-Scope 手册（UM08028）的要求准备，并用旧版 GDB 旁证了调试信息可读。
- `download.bat` 只试过试运行和报错路径，没有执行过真正的烧录。

## 注意事项

- `.bat` 文件只能写 ASCII。cmd.exe 会把 UTF-8 的中文注释当成命令执行。
- `build\` 被 `.gitignore` 忽略，里面的东西不进仓库。
- `syscalls.o` 不用 LTO 编译（Makefile 里单独给它去掉 `-flto`）。开 LTO（默认）时，只被非 LTO 的 newlib 引用的符号（`_write`、`_read`、`_close` 等）会被丢弃，固件里一旦用了 `printf` 这类库函数，链接就报 `undefined reference to "_write"`。固件不用 `printf` 时这条规则不改变镜像（2026-12-15 核对：加这条规则前后 `Project.bin` 的校验和相同）。
- `build.bat clean` 清理的始终是默认的 `build\`：它的 `clean` 那一步不带后面的参数，所以 `build.bat clean BUILD_DIR=xxx` 会删掉默认目录，再用 `BUILD_DIR=xxx` 重建。
