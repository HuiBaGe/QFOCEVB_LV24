# QFOCEVB_LV24 — 开源 FOC 电机驱动开发板

![MCU](https://img.shields.io/badge/MCU-GD32F303CCT6-2F73BF) ![输入](https://img.shields.io/badge/输入-7--24%20V-2F73BF) ![输出](https://img.shields.io/badge/输出-最大%205%20A-2F73BF) ![FOC](https://img.shields.io/badge/FOC-无感%20%C2%B7%20有感-2F73BF) ![EDA](https://img.shields.io/badge/EDA-%E5%98%89%E5%88%9B%E7%AB%8BEDA%E4%B8%93%E4%B8%9A%E7%89%88-2F73BF)

[English](README.md) | **简体中文**

> QFOCEVB_LV24 是一款开源硬件的 FOC（磁场定向控制）电机开发板，适用于三相 PMSM / BLDC 电机：7–24 V 输入、最大 5 A 输出，GD32F303 + EG2124A + NC008NDG 功率级，三电阻电流采样，带硬件过流保护和防反接保护。面向**无感 FOC 与有感 FOC** 的学习、教学与快速原型开发。

<!-- 图片通过 jsDelivr（cdn.jsdelivr.net/gh/<owner>/<repo>@main/…）引用，这样 GitHub 会经由它的图片代理（camo.githubusercontent.com）加载：部分网络无法访问 raw.githubusercontent.com。图片文件本身保存在 docs/images/。 -->

<p align="center">
  <img src="https://cdn.jsdelivr.net/gh/HuiBaGe/QFOCEVB_LV24@main/docs/images/board-top.jpg" alt="QFOCEVB_LV24 开发板正面" width="640">
</p>
<p align="center"><i>QFOCEVB_LV24 V1.0 开发板，正面</i></p>

## 特点

- **硬件与固件都在本仓库** —— 原理图、PCB 图、嘉立创EDA专业版工程文件、BOM、产品规格书以及有感 FOC 固件源码全部在本仓库中。
- **附带无感与有感 FOC 固件** —— 本分支是有感 FOC 固件：KTH5502 磁编码器（16bit，SPI）接 PA15 / PB3 / PB4，带编码器校准、速度与位置控制。无感固件（滑模观测器 + PLL，I/F 启动，标签 `V0.1`）在 `main` 分支。两者都提供 Keil MDK 与 GCC 工程。
- **为自学 FOC 而准备** —— 底层的电流采集、电流重构和 PWM 发波已经调试好，换电机时固件自己做编码器校准，你可以把精力集中在算法上。详见[适用人群与支持范围](#适用人群与支持范围)。
- **完整的信号链** —— 三路 2 mΩ 低边采样电阻 + 14.24 倍差分放大（IA、IB、IBUS），母线电压与三相相电压采样，NTC 板温检测，板载调速电位计。
- **带保护的功率级** —— 低边 MOSFET 防反接（无二极管压降），电位计设定阈值的硬件过流比较器，每颗 MOSFET 并联 RC 吸收电路。
- **调试方便** —— 4 线 SWD 调试口，UART 以 JustFloat 格式输出波形（4 通道，4 Mbps），可接 VOFA+ 等上位机，6 路 PWM 排针可接逻辑分析仪，IA / IB / IBUS 测试点。
- **易于扩展** —— 全部空闲 GPIO 引至 2×10P 2.54mm 排针：UART / SPI / I²C / CAN 以及 3.3 V 电源。

## 技术规格

| 项目 | 参数 |
| --- | --- |
| 输入电压 | 7 – 24 V（覆盖 2S – 5S 锂电池及 12 V 供电系统） |
| 最大输出电流 | 5 A（请保证充分散热） |
| 适配电机 | 三相 PMSM / BLDC，典型适配 42 系列（NEMA 17 尺寸）24 V / 30 W 电机；本固件的默认参数与一颗 4 对极电机（1 Ω、1.5 mH）匹配；换其它电机时编码器校准由固件自己完成，电机参数填在 `foc_config.h` 里 |
| 主控 | GD32F303CCT6 —— Cortex®-M4，主频 120 MHz，256KB Flash / 48KB RAM，LQFP-48 |
| 栅极驱动器 | EG2124A 三相半桥驱动，12 V 供电，高边自举 |
| 功率级 | 6 × NC008NDG NMOS（30V / 6.4mΩ）+ 1 × NC008NDG 防反接 |
| 母线电容 | 3 × 470µF / 35V |
| 电流采样 | 3 × 2mΩ 低边采样电阻，3 × TLV9064 差分放大，增益 ≈ 14.24，偏置 1.65V → IA、IB、IBUS |
| 电压采样 | 母线电压 + 三相相电压，200kΩ : 10kΩ 分压（分压比 ≈ 21 : 1） |
| 保护 | 低边防反接；硬件过流比较器（LM393），电位计设定阈值；NTC 板温监测 |
| PWM | TIMER0 互补 PWM，硬件死区（固件为 20kHz） |
| 位置反馈 | 通过排针外接 KTH5502 磁编码器（16bit，三线 SPI），接 PA15 / PB3 / PB4 |
| 固件 | 有感 FOC（本分支）：编码器校准、速度与位置控制，电位计调速，多重保护；无感 FOC 在 `main` 分支；Keil MDK 与 GCC 工程位于 `firmware/` |
| 调试 | 4 线 SWD 调试口（JLINK 等）；UART（3.3V TTL）以 JustFloat 格式输出波形（4 通道，4Mbps） |
| 扩展 | 2×10P 2.54mm 排针，全部空闲 GPIO 引出（UART / SPI / I²C / CAN），3.3V 对外供电 ≤ 30mA |
| 板载人机交互 | 调速电位计、过流阈值微调电位计、电源 LED、用户 LED |
| 测试点 | IA、IB、IBUS（放大后的电流信号）及 GND |
| PCB | 4 层板，73 × 46 mm，4 个 M3 安装孔，孔距 66 × 39 mm |
| 工作温度 | −20 – 70℃ |

## 系统框图

```mermaid
flowchart LR
    BAT["电源输入<br/>7 – 24 V"] --> RP["防反接电路<br/>Q1 NMOS 低边"]
    RP --> VBAT["VBAT"]
    VBAT --> INV["三相逆变器<br/>6 × NC008NDG"]
    INV --> M["电机 A / B / C"]
    VBAT --> L1["LM317 → 12 V"]
    L1 --> GD["EG2124A<br/>栅极驱动器"]
    GD --> INV
    L1 --> L2["HT7533-1 → 3.3 V"]
    L2 --> MCU["GD32F303CCT6"]
    MCU -- "6 路 PWM（TIMER0）" --> GD
    INV -- "3 × 2mΩ 采样电阻" --> AMP["TLV9064 × 3<br/>增益 14.24"]
    AMP -- "IA · IB · IBUS" --> MCU
    AMP -- "IBUS" --> OC["LM393<br/>比较器"]
    OC -- "BRKI（PB12）" --> MCU
    MCU --- H["SWD · UART · 2×10 GPIO<br/>PWM 排针 · 电位计"]
```

## GPIO 排针 H2（2×10P，2.54mm）

从板子正面看，**1 脚在左上角**，即靠近调速电位计的那一端。奇数脚为外侧一列（靠板边），偶数脚为内侧一列。

| 引脚 | 信号 | MCU 引脚 | 功能 | 引脚 | 信号 | MCU 引脚 | 功能 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 3.3V | — | 3.3V 对外供电，总电流 ≤ 30mA | 2 | NC | — | 未连接 |
| 3 | GND | — | 地 | 4 | PB11 | PB11 | USART2_RX / I2C1_SDA |
| 5 | PB7 | PB7 | USART0_RX | 6 | PB10 | PB10 | USART2_TX / I2C1_SCL |
| 7 | PB6 | PB6 | USART0_TX | 8 | PC15 | PC15 | GPIO |
| 9 | PB5 | PB5 | SPI0_MOSI | 10 | PC14 | PC14 | GPIO |
| 11 | PB4 | PB4 | SPI0_MISO | 12 | PB2 | PB2 | GPIO |
| 13 | PB3 | PB3 | SPI0_SCK | 14 | PB9 | PB9 | I2C0_SDA |
| 15 | PA15 | PA15 | SPI0_NSS | 16 | PB8 | PB8 | I2C0_SCL |
| 17 | PA12 | PA12 | CAN0_TX | 18 | 3.3V | — | 3.3V 对外供电，总电流 ≤ 30mA |
| 19 | PA11 | PA11 | CAN0_RX | 20 | GND | — | 地 |

> **关于 CAN 引脚的说明** —— 原理图上的网络标签写作 `PA12_CANRX` 和 `PA11_CANTX`，但按 GD32F303 数据手册，**PA11 是 CAN0_RX，PA12 是 CAN0_TX**。外接 CAN 收发器时请以上表列出的端口引脚为准。

<p align="center">
  <img src="https://cdn.jsdelivr.net/gh/HuiBaGe/QFOCEVB_LV24@main/docs/images/header-pinout-bottom.png" alt="GPIO 排针定义，背面视图" width="420">
</p>
<p align="center"><i>背面丝印上的排针定义（背面视图，V1.0 样机）</i></p>

完整的 MCU 引脚表、各电路原理和设计公式见 **[docs/zh/hardware.md](docs/zh/hardware.md)**。

## 快速上手

1. **供电** —— 将 7 – 24 V 电源接到 `+`（VBAT）和 `−` 焊盘。电源反接不会损坏板子；但超过 24V 不在保护范围内。
2. **电机** —— 三相线接到 `MA`、`MB`、`MC` 焊盘。
3. **编码器** —— KTH5502 接 GPIO 排针 `H2`：NSS → 第 15 脚（PA15），SCK → 第 13 脚（PB3），DATA → 第 11 脚（PB4），另接 3.3V 和 GND。
4. **过流阈值** —— 用微调电位计 `VR1` 设定（公式见硬件说明文档）。
5. **调试** —— 将 SWD 调试器（只能用 SWD —— JTAG 的引脚被编码器占用）接到排针 `U6`（1 GND、2 SWDIO、3 SWCLK、4 3.3V），烧录固件（见下文[固件](#固件)）。
6. **调参** —— 要观测实时波形，将 3.3V USB-TTL 模块接到 `PB6`（TX，H2 第 7 脚）和 `PB7`（RX，H2 第 5 脚），在支持 JustFloat 的上位机（如 VOFA+）中打开串口（波特率 4000000）。转速由板载电位计 `R7` 设定。

详细步骤见 **[docs/zh/getting-started.md](docs/zh/getting-started.md)**。

## 固件

[`firmware/`](firmware/) 是本板的 **GD32F303 有感 FOC 固件**（本分支 `main-sensored-foc`）。转子位置来自 SPI0 上的 KTH5502 磁编码器（`PA15` / `PB3` / `PB4`），电机从静止直接进入闭环，不需要定位和开环起动。固件带编码器校准、速度与位置控制，并通过 UART 输出 4 通道波形。默认参数在一颗 4 对极的 PMSM（Rs 约 1Ω、L 约 1.5mH）上实测得到。

无感 FOC 固件（标签 `V0.1`：滑模观测器 + I/F 起动）在 `main` 分支上。

### 固件功能

- **算法** —— 每个 PWM 周期（20kHz 中心对齐、死区 300ns）读一帧编码器，与 ADC 并行；二阶 PLL 得到转速和多圈位置。电流环每个 PWM 周期运行，速度环、位置环和状态机每 1ms 运行。
- **编码器校准** —— 用小电流拖动转子转一圈，固件自己测出电角度零位、计数方向和极对数（约 6 秒）。结果留在 RAM 里并立即生效；填到 `foc_config.h` 里可以保留。
- **控制** —— dq 电流 PI（增益由电机模型计算），带斜坡的速度 PI，以及带梯形轨迹的位置环（多圈位置，单位是圈）。
- **指令** —— 板载电位计 `R7`（0.5 – 2.5V 线性对应转速范围，低于 0.4V 停机）、C 接口，或者请求信箱 —— 调试器不改固件就能写。
- **保护** —— 软件过流、母线过压、母线欠压、编码器失效、位置跟随误差、过温（逆变器 NTC 与 MCU 内部温度传感器）保护；硬件比较器经 `TIMER0` 刹车输入（PB12）起作用；主循环卡死时由独立看门狗复位 MCU。故障会锁存，并以故障码形式给出。
- **波形输出** —— `USART0`（PB6 TX、PB7 RX）以 4000000 波特率按 JustFloat 帧输出 4 个通道 —— `ia`、`ib`、`ic`、`theta_e_rad` —— 可用 VOFA+ 等上位机查看。
- **诊断** —— 运行状态（`g_motor_ctrl`、`g_kth5502`、`g_speed_pot`、`g_adc_meas`）保存在 `volatile` 变量中，可用调试器 Watch 或 J-Scope 观察。

### 软件结构

```text
firmware/
├── Template/
│   ├── main.c、gd32f30x_it.c、systick.c   ← 应用入口、中断处理、时基
│   ├── app/                 ← 应用层：app、app_dev（UART DMA 队列、波形帧、刹车处理）、app_request（请求信箱）、
│   │                           speed_pot、systime
│   ├── foc/                 ← 控制层：motor_ctrl（状态机、三环）、foc_enc（编码器跟踪）、foc_enc_calib（编码器校准）、
│   │                           foc_pi、foc_svpwm、foc_transform、foc_math，以及 foc_config.h（全部参数）
│   ├── src/board/           ← 板级层：ZF_EVB_L24V1（引脚、PWM、ADC、UART、编码器 SPI0）、adcMeas、NTC 表
│   ├── src/encoder/         ← KTH5502 驱动（SPI0 三线：PA15 / PB3 / PB4）
│   ├── Keil5_project/       ← Keil MDK 工程（ARM Compiler 6）与 J-Link 工具脚本
│   └── GCC_project/         ← Makefile、链接脚本、启动文件、build.bat / download.bat
└── Firmware/                ← 驱动层：GD32F30x 标准外设库与 CMSIS
```

### 调试电机与实测结果

有感固件在一颗 **4 对极的 PMSM** 上调试，`foc_config.h` 中的默认参数与这颗电机匹配：

| 参数 | `foc_config.h` 默认值 |
| --- | --- |
| 极对数 `MOTOR_POLE_PAIRS` | 4（编码器校准实测） |
| 相电阻 `MOTOR_RESISTANCE_OHM` | 1.0 Ω |
| 电感 `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 1.46 mH / 1.44 mH |
| 磁链 `MOTOR_FLUX_LINKAGE_WB` | 6.5 × 10⁻³ Wb |
| 转动惯量 `MOTOR_ROTOR_INERTIA_KG_M2` | 0 —— 由用户填写（只有加速度前馈用到它） |

在本板上对这颗电机的实测（母线 12V，2026-12-15）：

| 项目 | 结果 |
| --- | --- |
| 编码器校准 | 4 对极，方向 +1，零位 3.71 rad（两次校准：3.689 / 3.725 rad） |
| 调速 | ±600rpm 和 1000rpm：稳态误差小于 3rpm，d 轴电流平均值小于 0.005A |
| 定位 | 5 圈约 0.7 秒，残差小于 1°（机械角） |
| 编码器链路 | 20kHz 读帧，最终测试 19 万帧 0 坏帧 |

**换其它电机**的做法相同：接好编码器，用调试器通过请求信箱做编码器校准，把极对数、编码器方向与零位、Rs、Ld、Lq 填到 `foc_config.h`，再整定环路 —— 见[固件指南](docs/zh/firmware.md#5-新电机调试流程)。**3505 电机仍然是本板建议的配套电机** —— 它是 `main` 分支上无感固件的参考电机（9 对极、0.083Ω、30µH）。它还没有用本分支的有感固件上板验证过。

### 编译、烧录与配置

| 事项 | 做法 |
| --- | --- |
| 用 Keil MDK 编译 | 打开 `firmware/Template/Keil5_project/Project.uvprojx`（目标 `GD32F303_FOC`，ARM Compiler 6，需安装 GigaDevice GD32F30x DFP），编译后用调试器下载 |
| 用 GCC 编译 | 运行 `firmware/Template/GCC_project/build.bat`（arm-none-eabi-gcc + GNU make）；`build.bat flash` 用 J-Link 烧录 hex。说明见 [GCC_project/README.md](firmware/Template/GCC_project/README.md) |
| 接编码器 | KTH5502 接 `H2`：NSS → 第 15 脚（PA15），SCK → 第 13 脚（PB3），DATA → 第 11 脚（PB4），另接 3.3V 和 GND。调试器只能用 SWD —— JTAG 的引脚被编码器占用了 |
| 适配你的电机 | 做编码器校准，然后把极对数、编码器方向与零位、Rs、Ld、Lq 填到 `firmware/Template/foc/foc_config.h` |
| 用调试器控制 | 写 `g_app_request`（`op`、`arg0`）：调速、定位、校准 —— 见[固件指南](docs/zh/firmware.md#6-请求信箱用调试器控制电机) |
| 调速电位计 | 低于 0.4V：停机并清除锁存故障；达到 0.5V：启动；0.5 – 2.5V 线性对应转速范围 |

两个工程均按 `GD32F303RC` 配置（256KB Flash / 48KB RAM，与板上 GD32F303CCT6 的存储容量相同）。代码注释部分为中英双语、部分仅中文；GCC 说明为中文。

### 故障码

`g_motor_ctrl.fault` 是一个位图。故障锁存时用户 LED 以 5Hz 快闪；把电位计拧到 0.4V 以下（或请求信箱 `op = 1`）即可清除。电机不起动又没有故障时，`g_motor_ctrl.start_refused` 给出原因（1 = 编码器未校准，2 = 编码器没有有效读数）。

| 故障码 | 含义 | 常见处置 |
| --- | --- | --- |
| `0x01` | 过流 / 硬件刹车 | 查相序、降低电流环带宽、核对 `PROTECT_OVERCURRENT_TRIP_A` 与板上 VR1 刹车电位器 |
| `0x02` / `0x04` | 过压 / 欠压 | 查母线供电或放宽减速度（减速反灌抬升母线） |
| `0x08` | 编码器失效 | 查编码器接线和 3.3V 供电；看 `g_kth5502.flags` |
| `0x10` | 位置跟随误差过大 | 降低位置轨迹的速度或加速度，检查 `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | 过温 | 查散热及 `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

编码器校准、新电机调试和请求信箱的分步说明见 **[docs/zh/firmware.md](docs/zh/firmware.md)**。

## 仓库结构

```
.
├── README.md                     ← English
├── README.zh-CN.md               ← 本文件
├── docs/
│   ├── en/                       ← Hardware description, getting started, firmware guide
│   ├── zh/                       ← 硬件说明、快速上手、固件指南
│   └── images/                   ← 图片
├── firmware/
│   ├── Template/                 ← 应用层、FOC 控制算法、板级代码，Keil MDK 与 GCC 工程
│   └── Firmware/                 ← GD32F30x 标准外设库与 CMSIS
└── hardware/
    ├── project/                  ← 嘉立创EDA专业版工程文件（.epro2）—— 原理图 + PCB 源文件
    ├── schematic/                ← 原理图（PDF）
    ├── pcb/                      ← PCB 图（PDF）：装配图、尺寸图、BOM 表
    ├── bom/                      ← BOM（立创导出的 xlsx、CSV）
    └── datasheet/                ← 产品规格书 V1.0（中文）
```

打开设计源文件：安装**嘉立创EDA专业版（LCEDA Pro）**，导入 `hardware/project/ProPrj_ZFOCEVB_LV24_V1_2026-12-07.epro2`（*文件 → 导入 → 嘉立创EDA专业版*）。

## 文档

| 文档 | 简体中文 | English |
| --- | --- | --- |
| 硬件说明 | [docs/zh/hardware.md](docs/zh/hardware.md) | [docs/en/hardware.md](docs/en/hardware.md) |
| 快速上手 | [docs/zh/getting-started.md](docs/zh/getting-started.md) | [docs/en/getting-started.md](docs/en/getting-started.md) |
| 固件指南（算法、新电机调试、故障码） | [docs/zh/firmware.md](docs/zh/firmware.md) | [docs/en/firmware.md](docs/en/firmware.md) |
| 固件 GCC 编译与烧录说明 | [firmware/Template/GCC_project/README.md](firmware/Template/GCC_project/README.md) | — |
| 产品规格书 V1.0 | [PDF](hardware/datasheet/ZFOCEVB_LV24_V1_Datasheet_V1.0_zh-CN.pdf) | — |
| 原理图 | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| PCB 图 | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| BOM | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) |

## 状态

| | |
| --- | --- |
| 硬件 V1.0 | 已发布 —— 见本仓库 |
| 无感 FOC 固件 | 已发布 —— `main` 分支，标签 `V0.1` |
| 有感 FOC 固件（KTH5502） | 在本分支（`main-sensored-foc`）：编码器校准、速度与位置控制 —— 控制环路已在板上用一颗 4 对极电机验证 |
| FOTA 上位机 | 尚未发布；已发布的固件以 JustFloat 格式输出波形，任何支持该格式的上位机都可以显示 |

## 适用人群与支持范围

QFOCEVB_LV24 主要提供给热爱学习 FOC 的朋友，用于自学、FOC 算法调试和算法改写。

- **已经调试好的部分** —— 基础的电流采集、电流重构和 PWM 发波都已在固件中调试完成，性能良好。学习 FOC 时，你可以把重点放在算法上。
- **不包含的部分** —— 本店不提供 FOC 教程、FOC 培训或代码讲解。

## 定制服务

作者基于本平台提供定制设计服务：

- **定制 PCB** —— 在本开源设计基础上修改，或按需求全新设计：板子尺寸与接插件、采样方案（单电阻 / 双电阻 / 三电阻）、电压电流等级、编码器 / RS485 / CAN 接口、面向量产的成本优化版本。
- **定制软件** —— 针对你的电机和板子移植、调试 FOC 固件，定制控制与保护逻辑、通信协议、上位机以及固件升级。

👉 详情请访问官网 **[https://zfoc.cn](https://zfoc.cn)**，或通过 GitHub 联系。

如果你需要的是产品级驱动模块而不是开发板，可以了解作者的 **ZF-FOC-CORE**（7 – 32V、持续 20A、电机参数自辨识、固件 OTA、BLE + 小程序调参）—— 对比见 [docs/zh/hardware.md](docs/zh/hardware.md#相关产品zf-foc-core)。

## 许可证

待定。在本仓库加入 `LICENSE` 文件之前，硬件设计文件、固件、文档和图片的所有权利归作者所有。固件中包含的第三方代码采用 BSD 3 条款许可（GigaDevice GD32F30x 固件库、Arm CMSIS），源文件中保留了其许可声明。

## 作者

**HuibaGe（灰粑哥）** —— FOC 电机驱动设计开发者，专注于 FOC 开源硬件以及有感 / 无感 FOC 方案。

- GitHub：[@HuiBaGe](https://github.com/HuiBaGe)
- 官网：[https://zfoc.cn](https://zfoc.cn)
