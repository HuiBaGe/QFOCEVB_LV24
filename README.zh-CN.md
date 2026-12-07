# ZFOCEVB_LV24 — 开源 FOC 电机驱动开发板

![MCU](https://img.shields.io/badge/MCU-GD32F303CCT6-2F73BF) ![输入](https://img.shields.io/badge/输入-7--24%20V-2F73BF) ![输出](https://img.shields.io/badge/输出-最大%205%20A-2F73BF) ![FOC](https://img.shields.io/badge/FOC-无感%20%C2%B7%20有感-2F73BF) ![EDA](https://img.shields.io/badge/EDA-%E5%98%89%E5%88%9B%E7%AB%8BEDA%E4%B8%93%E4%B8%9A%E7%89%88-2F73BF)

[English](README.md) | **简体中文**

> ZFOCEVB_LV24 是一款开源硬件的 FOC（磁场定向控制）电机开发板，适用于三相 PMSM / BLDC 电机：7–24 V 输入、最大 5 A 输出，GD32F303 + EG2124A + NC008NDG 功率级，三电阻电流采样，带硬件过流保护和防反接保护。面向**无感 FOC 与有感 FOC** 的学习、教学与快速原型开发。

<p align="center">
  <img src="docs/images/board-top.jpg" alt="ZFOCEVB_LV24 开发板正面" width="640">
</p>
<p align="center"><i>ZFOCEVB_LV24 V1.0 开发板，正面</i></p>

## 特点

- **完全开源的硬件** —— 原理图、PCB 图、嘉立创EDA专业版工程文件、BOM 和产品规格书全部在本仓库中。
- **无感 + 有感 FOC** —— 可运行无感 FOC（观测器估算转子位置，I/F 启动）；也可搭配 KTH5502 磁编码器（16bit，SPI / I²C）运行有感 FOC。
- **完整的信号链** —— 三路 2 mΩ 低边采样电阻 + 14.24 倍差分放大（IA、IB、IBUS），母线电压与三相相电压采样，NTC 板温检测，板载调速电位计。
- **带保护的功率级** —— 低边 MOSFET 防反接（无二极管压降），电位计设定阈值的硬件过流比较器，每颗 MOSFET 并联 RC 吸收电路。
- **调试方便** —— 4 线 SWD 调试口，UART 适配 FOTA 上位机（实时观测变量波形、设定转速），6 路 PWM 排针可接逻辑分析仪，IA / IB / IBUS 测试点。
- **易于扩展** —— 全部空闲 GPIO 引至 2×10P 2.54mm 排针：UART / SPI / I²C / CAN 以及 3.3 V 电源。

## 技术规格

| 项目 | 参数 |
| --- | --- |
| 输入电压 | 7 – 24 V（覆盖 2S – 5S 锂电池及 12 V 供电系统） |
| 最大输出电流 | 5 A（请保证充分散热） |
| 适配电机 | 三相 PMSM / BLDC，典型适配 42 系列（NEMA 17 尺寸）24 V / 30 W 电机 |
| 主控 | GD32F303CCT6 —— Cortex®-M4，主频 120 MHz，256KB Flash / 48KB RAM，LQFP-48 |
| 栅极驱动器 | EG2124A 三相半桥驱动，12 V 供电，高边自举 |
| 功率级 | 6 × NC008NDG NMOS（30V / 6.4mΩ）+ 1 × NC008NDG 防反接 |
| 母线电容 | 3 × 470µF / 35V |
| 电流采样 | 3 × 2mΩ 低边采样电阻，3 × TLV9064 差分放大，增益 ≈ 14.24，偏置 1.65V → IA、IB、IBUS |
| 电压采样 | 母线电压 + 三相相电压，200kΩ : 10kΩ 分压（分压比 ≈ 21 : 1） |
| 保护 | 低边防反接；硬件过流比较器（LM393），电位计设定阈值；NTC 板温监测 |
| PWM | TIMER0 互补 PWM，硬件死区（固件默认 20kHz） |
| 位置反馈 | 无感（观测器），或通过排针外接 KTH5502 磁编码器（16bit，SPI / I²C） |
| 调试 | 4 线 SWD 调试口（JLINK 等），UART（3.3V TTL）适配 FOTA 上位机 |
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
  <img src="docs/images/header-pinout-bottom.png" alt="GPIO 排针定义，背面视图" width="420">
</p>
<p align="center"><i>背面丝印上的排针定义（背面视图，V1.0 样机）</i></p>

完整的 MCU 引脚表、各电路原理和设计公式见 **[docs/zh/hardware.md](docs/zh/hardware.md)**。

## 快速上手

1. **供电** —— 将 7 – 24 V 电源接到 `+`（VBAT）和 `−` 焊盘。电源反接不会损坏板子；但超过 24V 不在保护范围内。
2. **电机** —— 三相线接到 `MA`、`MB`、`MC` 焊盘。
3. **过流阈值** —— 用微调电位计 `VR1` 设定（公式见硬件说明文档）。
4. **调试** —— 将 SWD 调试器接到排针 `U6`（1 GND、2 SWDIO、3 SWCLK、4 3.3V），烧录固件。
5. **调参** —— 将 3.3V USB-TTL 模块接到 `PB6`（TX，H2 第 7 脚）和 `PB7`（RX，H2 第 5 脚），用 FOTA 上位机实时观测波形并设定转速。

详细步骤见 **[docs/zh/getting-started.md](docs/zh/getting-started.md)**。

## 仓库结构

```
.
├── README.md                     ← English
├── README.zh-CN.md               ← 本文件
├── docs/
│   ├── en/                       ← Hardware description, getting started
│   ├── zh/                       ← 硬件说明、快速上手
│   └── images/                   ← 图片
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
| 产品规格书 V1.0 | [PDF](hardware/datasheet/ZFOCEVB_LV24_V1_Datasheet_V1.0_zh-CN.pdf) | — |
| 原理图 | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| PCB 图 | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| BOM | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) |

## 状态

| | |
| --- | --- |
| 硬件 V1.0 | 已发布 —— 见本仓库 |
| 无感 FOC 固件 | 已完成 |
| 有感 FOC 固件（KTH5502） | 开发中 |
| 固件与 FOTA 上位机 | 由作者在独立仓库维护 |

## 定制服务

作者基于本平台提供定制设计服务：

- **定制 PCB** —— 在本开源设计基础上修改，或按需求全新设计：板子尺寸与接插件、采样方案（单电阻 / 双电阻 / 三电阻）、电压电流等级、编码器 / RS485 / CAN 接口、面向量产的成本优化版本。
- **定制软件** —— 针对你的电机和板子移植、调试 FOC 固件，定制控制与保护逻辑、通信协议、上位机以及固件升级。

👉 详情请访问官网 **[https://zfoc.cn](https://zfoc.cn)**，或通过 GitHub 联系。

如果你需要的是产品级驱动模块而不是开发板，可以了解作者的 **ZF-FOC-CORE**（7 – 32V、持续 20A、电机参数自辨识、固件 OTA、BLE + 小程序调参）—— 对比见 [docs/zh/hardware.md](docs/zh/hardware.md#相关产品zf-foc-core)。

## 许可证

待定。在本仓库加入 `LICENSE` 文件之前，硬件设计文件、文档和图片的所有权利归作者所有。

## 作者

**HuibaGe（灰粑哥）** —— FOC 电机驱动设计开发者，专注于 FOC 开源硬件以及有感 / 无感 FOC 方案。

- GitHub：[@HuiBaGe](https://github.com/HuiBaGe)
- 官网：[https://zfoc.cn](https://zfoc.cn)
