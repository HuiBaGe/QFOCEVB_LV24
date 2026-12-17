# 固件指南 —— GD32F303 有感 FOC

[← 返回 README](../../README.zh-CN.md) | [English](../en/firmware.md)

本文介绍分支 `main-sensored-foc` 上 [`firmware/`](../../firmware/) 中的有感 FOC 固件：它做什么、如何编译烧录、如何接线，以及如何让一颗新电机转起来。硬件背景见[硬件说明](hardware.md)，板子的入门步骤见[快速上手](getting-started.md)。

无感 FOC 固件（标签 `V0.1`，滑模观测器 + I/F 起动）在 `main` 分支上，另有它自己的固件指南。

## 目录

1. [概述](#1-概述)
2. [软件结构](#2-软件结构)
3. [编译与烧录](#3-编译与烧录)
4. [接线与上电自检](#4-接线与上电自检)
5. [新电机调试流程](#5-新电机调试流程)
6. [请求信箱：用调试器控制电机](#6-请求信箱用调试器控制电机)
7. [波形输出](#7-波形输出)
8. [故障码](#8-故障码)
9. [参数速查](#9-参数速查)

## 1. 概述

固件在板上的 GD32F303（120 MHz，20kHz 中心对齐 PWM）上运行有感 FOC，转子位置来自 KTH5502 磁编码器：

- **位置反馈** —— KTH5502（3D 霍尔，16 位绝对机械角）接 SPI0，只用三根信号线：NSS `PA15`、SCK `PB3`、DATA `PB4`（芯片的 SDI 与 SDO 共用一根线）。电流环中断每个 PWM 周期读一帧角度，约 11µs（实测最长约 19µs），与 ADC 转换并行。
- **电角度** —— `θe = wrap(dir × P × θm + offset)`。极对数 `P`、计数方向 `dir` 和零位 `offset` 由**编码器校准**测得（也可以直接填在 `foc_config.h` 里）。
- **转速** —— 一个跟踪电角度的二阶 PLL，同时输出多圈机械位置。
- **起动** —— 转子位置始终已知，不需要定位和强拖，从静止直接进入闭环；最低转速只受编码器分辨率限制。
- **闭环** —— dq 电流环（20kHz）→ 速度环 PI（1ms）→ 位置环（1ms，仅在位置模式）。位置以机械圈为单位，支持多圈。
- **指令来源** —— 板载调速电位计（默认开启）、应用代码调用 C 接口，或者调试器直接写请求信箱 `g_app_request`。
- **编码器校准** —— 用小电流拖动转子转一整圈，自动测出零位、方向和极对数，约 6 秒。
- **保护** —— 软件过流、母线过压 / 欠压、编码器失效、位置跟随误差、过温；硬件比较器走 `TIMER0` 刹车输入；独立看门狗。
- **波形输出** —— UART 以 JustFloat 帧输出 4 个通道，波特率 4Mbps。

控制器是一个在 1ms 任务中运行的状态机：

| 状态 | 名称 | 说明 |
| --- | --- | --- |
| 0 | `IDLE` | PWM 输出关闭 |
| 4 | `RUN` | 闭环运行。`control_mode` 为 0 是速度模式，1 是位置模式 |
| 6 | `FAULT` | 故障锁存，PWM 输出关闭 |
| 7 | `ENC_CALIB` | 编码器校准，小电流拖动转子 |

从 `IDLE` 起动电机之前会检查两件事：编码器已校准（或已填好编译期校准值），并且编码器有有效读数。任何一条不满足，起动被拒绝，原因记在 `g_motor_ctrl.start_refused`（见[第 8 节](#8-故障码)）。

快环在 TIMER0 更新中断中以 20kHz 运行：读编码器 → 等待 ADC → 相电流与母线电压 → 编码器跟踪（电角度、转速、位置）→ Park 变换 → 电流环 → 反 Park 变换 → SVPWM。主循环运行 1ms 任务（速度环、位置环、状态机）、UART 发送、100ms 任务（电位计、温度监测、故障 LED）和 1s 心跳，并喂独立看门狗。

## 2. 软件结构

```text
firmware/
├── Template/
│   ├── main.c、gd32f30x_it.c、systick.c   ← 应用入口、中断处理、时基
│   ├── app/                 ← 应用层：app、app_dev（UART DMA 队列、波形帧、刹车处理）、app_request（请求信箱）、
│   │                           speed_pot、systime
│   ├── foc/                 ← 控制层：motor_ctrl（状态机、三环）、foc_enc（编码器跟踪）、foc_enc_calib（编码器校准）、
│   │                           foc_pi、foc_svpwm、foc_transform、foc_math，foc_config.h（全部电机与算法参数）
│   ├── src/board/           ← 板级层：ZF_EVB_L24V1（引脚、PWM、ADC、UART、编码器 SPI0 引脚）、adcMeas、NTC 表
│   ├── src/encoder/         ← KTH5502 驱动：kth5502.c（协议与状态机）、kth5502_bus.c（三线 SPI 帧时序）
│   ├── Keil5_project/       ← Keil MDK 工程（ARM Compiler 6）与 J-Link 工具脚本
│   └── GCC_project/         ← Makefile、链接脚本、启动文件、build.bat / download.bat
└── Firmware/                ← 驱动层：GD32F30x 标准外设库与 CMSIS
```

算法的全部参数集中在一个头文件 `foc/foc_config.h` 中，分成 6 节：电机、三环、编码器、编码器校准、保护、电位计。与板子相关的部分 —— 引脚分配、采样电阻与分压参数、温度阈值 —— 都在 `src/board/ZF_EVB_L24V1.h` 中，因此换到别的板子时只需替换板级层，控制代码可以复用。

## 3. 编译与烧录

两个工程编译的是同一份源码：

| 工程 | 路径 | 工具链 |
| --- | --- | --- |
| Keil MDK | `firmware/Template/Keil5_project/Project.uvprojx`（目标 `GD32F303_FOC`） | ARM Compiler 6、GigaDevice GD32F30x DFP |
| GCC | `firmware/Template/GCC_project/`（`build.bat` 或 `mingw32-make`） | arm-none-eabi-gcc、GNU make 4.0 以上 |

- **Keil** —— 打开工程、编译，然后用调试器下载。工程按 J-Link 配置，请在调试设置中选择自己的调试器。
- **GCC** —— `build.bat` 生成 `build\Project.hex`、`.bin` 和 `.elf`；`build.bat flash` 用 J-Link 烧录 hex。详细说明（中文）见 [GCC_project/README.md](../../firmware/Template/GCC_project/README.md)。

固件是从 `0x08000000` 起始的单一镜像（256KB Flash、48KB RAM），没有 bootloader，板上 `BOOT0` 接地。镜像大小：GCC 约 19KB Flash、4.0KB RAM，Keil 约 21KB Flash、3.5KB RAM。

两个工程选择的器件都是 `GD32F303RC`。板上使用的是 `GD32F303CCT6`，两者的 Flash 和 RAM 相同，固件可以直接运行。

`app/app_setup.h` 里有两个编译开关：`APP_SPEED_POT_ENABLE`（默认 1，关闭后电机只受接口控制）和 `APP_SCOPE_LOG_ENABLE`（默认 1，UART 波形输出）。

## 4. 接线与上电自检

### 编码器接线

KTH5502 接到 GPIO 排针 `H2`，只用三根信号线：

| 编码器信号 | `H2` 引脚 | MCU 引脚 | 说明 |
| --- | --- | --- | --- |
| VCC（3.3 V） | 1 或 18 | — | 必须与 MCU 同为 3.3 V |
| GND | 3 或 20 | — | |
| SENB / CS（片选） | 15 | PA15 | `SPI0_NSS`，软件控制 |
| SCK（时钟） | 13 | PB3 | `SPI0_SCK`，3.75MHz |
| DATA（数据） | 11 | PB4 | `SPI0_MISO`，双向：命令由 MCU 发出，数据由芯片返回 |

- 这是三线 SPI：芯片的 SDI 和 SDO 内部共用一根线，不需要接 MOSI。
- 芯片的 MODE 引脚悬空即可（内部上拉，默认 SPI / I²C 模式）。
- `PA15`、`PB3`、`PB4` 复位后是 JTAG 引脚。固件把 JTAG 关掉、只留 SWD，这三个脚才能给编码器用，所以**调试器只能用 SWD 接口**。
- 换编码器芯片或挪动磁铁后，零位会变，需要重新校准。

### 上电自检

1. 电位计拧到最低（低于 0.4V）后给板子上电。无故障时用户 LED 以 1Hz 慢闪；有锁存故障时以 5Hz 快闪。
2. 在调试器的 Watch 窗口核对：
   - `g_kth5502.flags`： bit0（READY）、bit1（CM，已进入连续测量模式）、bit2（CRC 校验已开启）都应为 1。如果 bit5（NO_RESP）为 1，说明芯片没有应答，查接线和供电。
   - `g_kth5502.total_err` 应为 0 或不增长，`g_kth5502.spi_timeouts` 应为 0。
   - `g_motor_ctrl.vbus` 与万用表读数一致。
   - 手转电机，`g_kth5502.raw`（0 ~ 65535 一圈）平滑变化。
   - `g_motor_ctrl.encoder.calibrated` 为 1：固件用的是 `foc_config.h` 第 3 节里的编译期校准值。

## 5. 新电机调试流程

所有参数集中在 `firmware/Template/foc/foc_config.h`，下面的“第 N 节”指该文件中的分节。换电机按顺序做下面五步；编码器校准、调速和定位指令可以用[请求信箱](#6-请求信箱用调试器控制电机)从调试器发起，不用改固件。

### 第 1 步：保护限值与保守的电流

1. **保护限值**（第 5 节）：按电源和电机设置 `PROTECT_OVERVOLTAGE_V`、`PROTECT_UNDERVOLTAGE_V`、`PROTECT_OVERCURRENT_TRIP_A`。QFOCEVB_LV24 的额定电流是 5A，请对照它核对这些值。
2. **电流限幅**（第 2 节）：`SPEED_LOOP_OUTPUT_LIMIT_A` 是 q 轴电流上限，先取电机额定电流的 20% ~ 30%。
3. **拖动电流**：编码器校准用 `ENC_CALIB_CURRENT_A`（第 4 节）。从小电流开始，以转子能平稳跟着走为准。
4. 直流电源先限流。

### 第 2 步：编码器校准（零位、方向、极对数）

校准让电流矢量拖着转子转一整圈，边转边记录“命令电角度 ~ 编码器读数”，最小二乘拟合这条直线：斜率就是 `dir × P`，截距给出零位。零位从两个方向各逼近一次取平均，摩擦和齿槽造成的停点偏差相互抵消。

- 转子必须能**自由转动一整圈**，并且编码器读数正常。
- 起动：`motor_ctrl_encoder_calibrate_start()`，或请求信箱 `op = 3`。4 对极的电机约 6 秒。
- 期间 `g_motor_ctrl.state` 为 7，结束后回到 0。校准期间转动电位计或下发转速指令会中止校准。
- 结果在 `g_motor_ctrl.enc_calib`：`pole_pairs`、`direction`（+1 / −1）、`offset_rad`，`state` 为 20 表示完成，21 表示失败（原因见 `fault`）。
- 结果只保存在 RAM 里，并且**立即生效**。要保留到下次上电，把这三个值填到 `foc_config.h` 第 3 节：

```c
#define ENCODER_DIRECTION      (+1)
#define ENCODER_OFFSET_RAD     (3.71f)
```

极对数填到第 1 节的 `MOTOR_POLE_PAIRS`。

拖动速度、加速度、判定门限和超时都在第 4 节。电流太小、转子不动时加大 `ENC_CALIB_CURRENT_A`；惯量大或摩擦大的电机可以降低 `ENC_CALIB_ELEC_SPEED_RAD_PER_S`。

### 第 3 步：电机参数（Rs、Ld、Lq）

电流环按电机模型整定（`Kp = L·ωc`、`Ki = R·ωc`），所以 `foc_config.h` 第 1 节的三个参数要与你的电机一致。它们是编译期常量：填好后重新编译、烧录。

- `MOTOR_RESISTANCE_OHM`：相电阻。取电机手册的值，或者断开电机后量任意两根相线之间的电阻 —— 相电阻是它的一半（等效星形接法）。
- `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H`：d 轴 / q 轴电感。取手册的值，或者用 LCR 表在 1kHz 下量任意两根相线之间的电感：表贴式电机 `Ld` ≈ `Lq` ≈ 读数的一半；内置式电机的读数随转子位置在 2 `Ld` 与 2 `Lq` 之间变化。
- 这几个值大致准确就够了。如果电流环有啸叫或振荡，说明填入的电感偏大或电阻偏小：修正它们，或者降低 `CURRENT_LOOP_BANDWIDTH_HZ`（第 2 节）。

### 第 4 步：调速

零位和极对数有了之后就可以闭环运行。给一个中等转速（例如 600rpm），正反两个方向都试：

- 稳态下 `g_motor_ctrl.speed_rpm` 应接近给定；`g_motor_ctrl.id_avg`（256ms 平均的 d 轴电流）应接近 0，它偏大说明电角度零位有偏差。
- **电流环**：听到高频啸叫或看到电流纹波时，降低 `CURRENT_LOOP_BANDWIDTH_HZ`（默认 `1000 Hz`）。
- **速度环**：先加大 `SPEED_LOOP_KP_A_PER_RPM` 直到阶跃响应出现超调或振荡，再退回一半；然后调 `SPEED_LOOP_KI_A_PER_RPM_S`（`Kp / Ki` 取 `0.05 ~ 0.2 s`）。
- **动态**：按负载惯量调整 `SPEED_ACCELERATION_RPM_PER_S`、`SPEED_DECELERATION_RPM_PER_S`。

### 第 5 步：定位

`motor_ctrl_set_position()` 的目标是多圈机械位置，单位是圈；上电时的位置记为 0，`motor_ctrl_set_position_zero()` 可以把当前位置记为 0。

位置给定先经过梯形轨迹（限速、限加速度、按减速度恰好停在目标点），再由位置环 P 输出转速指令，直接给速度环，不再做转速斜坡。

- `POSITION_LOOP_KP_PER_S` 越大到位越快，太大超调或振荡。
- `POSITION_LOOP_SPEED_LIMIT_RPM`、`POSITION_LOOP_ACCEL_RPM_PER_S` 是轨迹的最高转速和加减速。
- 跟随误差超过 `POSITION_LOOP_FOLLOWING_ERROR_REV` 并持续 `POSITION_LOOP_FOLLOWING_ERROR_MS` 报故障 `0x10`：降低轨迹速度或加速度，或者放宽门限。

**转动惯量**：本固件只在位置环的加速度前馈里用到它。把 `POSITION_LOOP_ACCEL_FF_ENABLE` 设为 1 之前，先在 `MOTOR_ROTOR_INERTIA_KG_M2` 里填上转动惯量 `J`（转子加负载，kg·m²）。不知道时保持前馈关闭，固件其余部分不依赖惯量。

测法：电机空载闭环加速，记下 q 轴电流 `iq` 和机械角加速度 `α`，`J = Kt × iq / α`，其中 `Kt = 1.5 × P × ψf`（`ψf` 是 `MOTOR_FLUX_LINKAGE_WB`）。常见量级：云台电机约 `1e-6 ~ 1e-5`，57 机座伺服电机约 `1e-4 ~ 1e-3`。

## 6. 请求信箱：用调试器控制电机

不改固件，用调试器的内存窗口（Keil 的 Memory / Watch，或者 J-Scope、J-Link 命令行）写三个 32 位字就能控制电机：

```c
g_app_request.arg0 = 5.0f;   /* 1. 参数 (没有参数的命令不用写) */
g_app_request.op   = 5;      /* 2. 请求号 */
/* 3. 等 op 回到 0, 读 result */
```

| `op` | 作用 | `arg0` | `result` |
| --- | --- | --- | --- |
| 1 | 清除锁存故障 | — | 1 = 清除之前有故障 |
| 3 | 起动编码器校准 | — | 1 = 已起动 |
| 4 | 调速 | 目标转速 [rpm]，0 = 停机 | 实际生效的转速给定 |
| 5 | 定位 | 目标位置 [圈] | 0 = 起动被拒绝 |
| 6 | 当前位置记为 0 | — | 0 |
| 8 | 读状态 | — | 高 8 位是故障位图，低 8 位是状态 |
| 9 | 读位置 | — | `arg0` 变为实测位置 [圈] |

- `result` 为 −1 表示请求号无效。
- 校准的结果不通过信箱返回，在 `g_motor_ctrl.enc_calib` 里。
- `arg0` 是 32 位浮点数，写入时要按 IEEE 754 单精度写（例如 5.0 是 `0x40A00000`）。
- **与电位计的关系**：电位计不在零位时，调速或定位请求会接管控制权，电位计不再下发转速，直到它被拧回零位。电位计在零位时，它不下发任何指令，电机完全由接口控制。

## 7. 波形输出

`USART0` 在 PB6（TX）、PB7（RX）上每个电流环周期发送一个 JustFloat 帧 —— 4 个 32 位浮点数加帧尾 `0x7F800000` —— 波特率 4000000，8N1。发送队列满时整帧丢弃，因此不会破坏帧同步。通道在 `app_execute_adc_isr()`（`firmware/Template/app/app.c`）里传给 `app_dev_scope_log_isr()`：`I0 = ia`、`I1 = ib`、`I2 = ic`、`I3 = theta_e_rad`（Park 变换用的电角度）。

1. 接入 3.3V USB-TTL 模块：模块 RX ← PB6（H2 第 7 脚），模块 TX → PB7（H2 第 5 脚），GND → 第 3 脚。
2. 在 VOFA+ 中选择协议 **JustFloat**、对应串口，波特率 4000000。

## 8. 故障码

`g_motor_ctrl.fault` 是一个位图。故障锁存时用户 LED 以 5Hz 快闪；把电位计拧回 0.4V 以下、调用 `motor_ctrl_clear_fault()` 或请求信箱 `op = 1` 都可以清除。

| 故障码 | 含义 | 常见处置 |
| --- | --- | --- |
| `0x01` | 过流 / 硬件刹车 | 查相序和电流环带宽，核对 `PROTECT_OVERCURRENT_TRIP_A` 与板上 VR1 刹车电位器 |
| `0x02` / `0x04` | 过压 / 欠压 | 查母线供电或放宽减速度（减速反灌抬升母线） |
| `0x08` | 编码器失效 | 收到过有效读数之后，连续 5ms 没有有效读数（停机时同样锁存）。查接线、3.3V 供电和 MODE 引脚；看 `g_kth5502.flags`、`g_kth5502.total_err` |
| `0x10` | 位置跟随误差过大 | 降低位置轨迹的速度或加速度，检查 q 轴电流限幅 `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | 过温 | 检查散热，查看 `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

**起动被拒绝**（电机不转、也没有故障）：看 `g_motor_ctrl.start_refused`。

| 值 | 含义 | 处置 |
| --- | --- | --- |
| 0 | 没有被拒绝 | |
| 1 | 编码器未校准 | 做编码器校准，或在 `foc_config.h` 第 3 节填好校准值并把 `ENCODER_USE_COMPILE_TIME_CALIB` 设为 1 |
| 2 | 编码器没有有效读数 | 芯片还没配置完（上电后几十毫秒）、接线不对或芯片故障；看 `g_kth5502.flags` |

**编码器校准失败**（`g_motor_ctrl.enc_calib.state` 为 21，看 `fault`）：

| 值 | 含义 | 处置 |
| --- | --- | --- |
| 1 | 转子没动 | 加大 `ENC_CALIB_CURRENT_A`；确认编码器有读数 |
| 2 | 转了很多电角度仍没走满一圈 | 负载卡住；或极对数超出 `ENC_CALIB_MAX_POLE_PAIRS` |
| 3 | 拟合结果不一致 | 转子失步（降低拖动速度和加速度）或机械间隙过大 |
| 4 | 超时 | 看 `ENC_CALIB_TIMEOUT_MS` |
| 5 | 被中止 | 校准期间来了故障或运动指令 |

## 9. 参数速查

`foc/foc_config.h` 的出厂默认值 —— 这些是在**有感固件的调试电机**上实测得到的，不是通用值。这颗电机是 4 对极的 PMSM，`Rs` 约 1.0Ω、`Ld` / `Lq` 约 1.5mH。

无感固件的参考电机 3505（9 对极、0.083Ω、30µH）用本固件时需要先做编码器校准，并填入它的电机参数，这一组合还没有上板验证过。

| 分组 | 参数 | 默认值 | 含义 |
| --- | --- | --- | --- |
| 电机 | `MOTOR_POLE_PAIRS` | 4 | 极对数（编码器校准实测） |
| | `SPEED_MAX_RPM` | 3000rpm | 最高机械转速 |
| | `MOTOR_RESISTANCE_OHM` | 1.0Ω | 相电阻 |
| | `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 1.46mH / 1.44mH | d 轴 / q 轴电感 |
| | `MOTOR_FLUX_LINKAGE_WB` | 6.5 × 10⁻³ Wb | 永磁磁链 |
| | `MOTOR_ROTOR_INERTIA_KG_M2` | 0 | 转动惯量，由用户填写；0 = 不做加速度前馈 |
| 三环 | `CURRENT_LOOP_BANDWIDTH_HZ` | 1000Hz | 电流环带宽（`Kp = L × ωc`，`Ki = R × ωc`） |
| | `SPEED_LOOP_KP_A_PER_RPM` / `SPEED_LOOP_KI_A_PER_RPM_S` | 0.0006 / 0.012 | 速度环增益 |
| | `SPEED_LOOP_OUTPUT_LIMIT_A` | 2A | q 轴电流限幅 |
| | `SPEED_ACCELERATION_RPM_PER_S` / `SPEED_DECELERATION_RPM_PER_S` | 2000 / 2000rpm/s | 速度斜率 |
| | `SPEED_STOP_RPM` / `SPEED_MIN_RPM` | 5rpm / 1rpm | 停转确认阈值 / 最小非零指令 |
| | `POSITION_LOOP_KP_PER_S` | 20 /s | 位置环增益 |
| | `POSITION_LOOP_SPEED_LIMIT_RPM` | 1000rpm | 位置轨迹的最高转速 |
| | `POSITION_LOOP_ACCEL_RPM_PER_S` | 2000rpm/s | 位置轨迹的加减速 |
| | `POSITION_LOOP_FOLLOWING_ERROR_REV` / `_MS` | 1.0 圈 / 200ms | 跟随误差门限与确认时间 |
| | `POSITION_TARGET_LIMIT_REV` | 1000 圈 | 位置给定限幅 |
| 编码器 | `ENCODER_PLL_DAMPING_RATIO` / `ENCODER_PLL_NATURAL_FREQ_RAD_PER_S` | 1.0 / 300rad/s | 转速 PLL 的阻尼比与自然频率 |
| | `ENCODER_FAULT_TICKS` | 100 | 连续无效帧多少拍判故障（5ms） |
| | `ENCODER_USE_COMPILE_TIME_CALIB` | 1 | 1 = 上电直接用下面三个值 |
| | `ENCODER_DIRECTION` / `ENCODER_OFFSET_RAD` | +1 / 3.71rad | 计数方向与电角度零位（调试电机实测） |
| 编码器校准 | `ENC_CALIB_CURRENT_A` / `ENC_CALIB_ALIGN_MS` | 1.0A / 300ms | 拖动电流与零位定位保持时间 |
| | `ENC_CALIB_ELEC_SPEED_RAD_PER_S` | 2 圈电角转/s | 拖动电角速度 |
| | `ENC_CALIB_ELEC_ACCEL_RAD_PER_S2` | 10 圈电角转/s² | 拖动电角加速度 |
| 保护 | `PROTECT_OVERCURRENT_TRIP_A` | 20A | 软件过流阈值 |
| | `PROTECT_OVERVOLTAGE_V` / `PROTECT_UNDERVOLTAGE_V` | 26V / 10V | 母线电压范围 |
| 电位计 | `SPEED_POT_OFF_VOLTAGE_V` / `SPEED_POT_HYSTERESIS_V` | 0.4V / 0.1V | 停机（兼清故障）阈值与迟滞 |
| | `SPEED_POT_MIN_VOLTAGE_V` / `SPEED_POT_MAX_VOLTAGE_V` | 0.5V / 2.5V | 线性调速范围 |
| | `SPEED_POT_MIN_RPM` | 30rpm | 电位计最低转速 |

电位计在 0.5 – 2.5V 之间线性对应 `SPEED_POT_MIN_RPM` 到 `SPEED_MAX_RPM`。温度阈值（`BOARD_INVERTER_OVERTEMPERATURE_C` 120℃、`BOARD_MCU_OVERTEMPERATURE_C` 80℃）和采样换算系数在 `src/board/ZF_EVB_L24V1.h` 中。
