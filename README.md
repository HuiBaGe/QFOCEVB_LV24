# ZFOCEVB_LV24 — Open-Source FOC Motor Driver Development Board

![MCU](https://img.shields.io/badge/MCU-GD32F303CCT6-2F73BF) ![Input](https://img.shields.io/badge/Input-7--24%20V-2F73BF) ![Output](https://img.shields.io/badge/Output-up%20to%205%20A-2F73BF) ![FOC](https://img.shields.io/badge/FOC-sensorless%20%C2%B7%20sensored-2F73BF) ![EDA](https://img.shields.io/badge/EDA-LCEDA%20Pro%20(%E5%98%89%E7%AB%8B%E5%88%9BEDA%E4%B8%93%E4%B8%9A%E7%89%88)-2F73BF)

**English** | [简体中文](README.zh-CN.md)

> ZFOCEVB_LV24 is an open-source hardware FOC (Field-Oriented Control) development board for three-phase PMSM / BLDC motors: 7–24 V input, up to 5 A output, GD32F303 + EG2124A + NC008NDG power stage, three-shunt current sensing, hardware over-current protection and reverse-polarity protection. It is built for learning, teaching and rapid prototyping of **sensorless and sensored FOC**.

<p align="center">
  <img src="docs/images/board-top.jpg" alt="ZFOCEVB_LV24 board (top view)" width="640">
</p>
<p align="center"><i>ZFOCEVB_LV24 V1.0 board, top view</i></p>

## Highlights

- **Fully open-source hardware** — schematic, PCB drawings, the LCEDA Pro (EasyEDA Pro) project file, BOM and datasheet are all in this repository.
- **Sensorless + sensored FOC** — run sensorless FOC (observer-based, I/F start-up), or fit a KTH5502 magnetic encoder (16-bit, SPI / I²C) for sensored FOC.
- **Complete signal chain** — three 2 mΩ low-side shunts with 14.24× differential amplifiers (IA, IB, IBUS), bus-voltage and three phase-voltage sensing, NTC board-temperature sensing and an on-board speed potentiometer.
- **Protected power stage** — low-side reverse-polarity protection with a MOSFET (no diode drop), a hardware over-current comparator whose threshold is set by a trim potentiometer, and an RC snubber across every MOSFET.
- **Easy to debug** — 4-pin SWD header, UART for the FOTA host tool (live variable waveforms and speed control), a 6-pin PWM header for a logic analyzer, and IA / IB / IBUS test points.
- **Expandable** — every free GPIO on a 2×10 pin 2.54 mm header: UART, SPI, I²C and CAN pins plus 3.3 V power.

## Specifications

| Item | Value |
| --- | --- |
| Input voltage | 7 – 24 V (2S – 5S LiPo, 12 V systems) |
| Max output current | 5 A (make sure the board is adequately cooled) |
| Motor | Three-phase PMSM / BLDC; typically 42-series (NEMA 17 frame) motors, 24 V / 30 W |
| MCU | GD32F303CCT6 — Cortex®-M4 @ 120 MHz, 256 KB Flash / 48 KB RAM, LQFP-48 |
| Gate driver | EG2124A three-phase half-bridge driver, 12 V supply, bootstrap high sides |
| Power stage | 6 × NC008NDG NMOS (30 V, 6.4 mΩ) + 1 × NC008NDG for reverse-polarity protection |
| Bus capacitors | 3 × 470 µF / 35 V |
| Current sensing | 3 × 2 mΩ low-side shunts, 3 × TLV9064 differential amplifiers, gain ≈ 14.24, bias 1.65 V → IA, IB, IBUS |
| Voltage sensing | Bus voltage + three phase voltages, 200 kΩ : 10 kΩ dividers (÷ 21) |
| Protection | Low-side reverse-polarity protection; hardware over-current comparator (LM393) with potentiometer-set threshold; NTC board-temperature monitoring |
| PWM | TIMER0 complementary PWM with hardware dead time (20 kHz by default in the firmware) |
| Position feedback | Sensorless (observer), or KTH5502 magnetic encoder (16-bit, SPI / I²C) via the GPIO header |
| Debug & tuning | 4-pin SWD header (J-Link and compatible), UART (3.3 V TTL) for the FOTA host tool |
| Expansion | 2×10 pin 2.54 mm header with all free GPIOs (UART / SPI / I²C / CAN), 3.3 V ≤ 30 mA |
| On-board controls | Speed potentiometer, over-current threshold trimmer, power LED, user LED |
| Test points | IA, IB, IBUS (amplified current signals) and GND |
| PCB | 4 layers, 73 × 46 mm, 4 × M3 mounting holes on a 66 × 39 mm pattern |
| Operating temperature | −20 – 70 °C |

## Block diagram

```mermaid
flowchart LR
    BAT["Power input<br/>7 – 24 V"] --> RP["Reverse-polarity protection<br/>Q1 NMOS, low-side"]
    RP --> VBAT["VBAT"]
    VBAT --> INV["3-phase inverter<br/>6 × NC008NDG"]
    INV --> M["Motor A / B / C"]
    VBAT --> L1["LM317 → 12 V"]
    L1 --> GD["EG2124A<br/>gate driver"]
    GD --> INV
    L1 --> L2["HT7533-1 → 3.3 V"]
    L2 --> MCU["GD32F303CCT6"]
    MCU -- "6 × PWM (TIMER0)" --> GD
    INV -- "3 × 2 mΩ shunts" --> AMP["TLV9064 × 3<br/>gain 14.24"]
    AMP -- "IA · IB · IBUS" --> MCU
    AMP -- "IBUS" --> OC["LM393<br/>comparator"]
    OC -- "BRKI (PB12)" --> MCU
    MCU --- H["SWD · UART · 2×10 GPIO<br/>PWM header · potentiometers"]
```

## GPIO header H2 (2×10, 2.54 mm)

Seen from the top of the board, pin 1 is the **upper-left** pin — the end next to the speed potentiometer. Odd pins are the outer column (next to the board edge), even pins the inner column.

| Pin | Signal | MCU pin | Function | Pin | Signal | MCU pin | Function |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 3.3V | — | 3.3 V output, ≤ 30 mA in total | 2 | NC | — | Not connected |
| 3 | GND | — | Ground | 4 | PB11 | PB11 | USART2_RX / I2C1_SDA |
| 5 | PB7 | PB7 | USART0_RX | 6 | PB10 | PB10 | USART2_TX / I2C1_SCL |
| 7 | PB6 | PB6 | USART0_TX | 8 | PC15 | PC15 | GPIO |
| 9 | PB5 | PB5 | SPI0_MOSI | 10 | PC14 | PC14 | GPIO |
| 11 | PB4 | PB4 | SPI0_MISO | 12 | PB2 | PB2 | GPIO |
| 13 | PB3 | PB3 | SPI0_SCK | 14 | PB9 | PB9 | I2C0_SDA |
| 15 | PA15 | PA15 | SPI0_NSS | 16 | PB8 | PB8 | I2C0_SCL |
| 17 | PA12 | PA12 | CAN0_TX | 18 | 3.3V | — | 3.3 V output, ≤ 30 mA in total |
| 19 | PA11 | PA11 | CAN0_RX | 20 | GND | — | Ground |

> **Note on the CAN pins** — the net labels on the schematic read `PA12_CANRX` and `PA11_CANTX`, but according to the GD32F303 datasheet **PA11 is CAN0_RX and PA12 is CAN0_TX**. Wire your CAN transceiver to the port pins listed in the table above.

<p align="center">
  <img src="docs/images/header-pinout-bottom.png" alt="GPIO header pinout, bottom view" width="420">
</p>
<p align="center"><i>Header pinout printed on the bottom silkscreen (bottom view, V1.0 prototype)</i></p>

The complete MCU pin map, the theory of each circuit and all design formulas are in **[docs/en/hardware.md](docs/en/hardware.md)**.

## Quick start

1. **Power** — connect a 7 – 24 V supply to the `+` (VBAT) and `−` pads. Reversing the supply does not damage the board; exceeding 24 V is not protected against.
2. **Motor** — connect the three phases to the `MA`, `MB`, `MC` pads.
3. **Over-current threshold** — set it with trimmer `VR1` (see the formula in the hardware documentation).
4. **Debug** — connect a SWD debugger to header `U6` (1 GND, 2 SWDIO, 3 SWCLK, 4 3.3 V) and flash your firmware.
5. **Tuning** — connect a 3.3 V USB-TTL adapter to `PB6` (TX, H2 pin 7) and `PB7` (RX, H2 pin 5) and use the FOTA host tool to watch live waveforms and set the speed.

Step-by-step instructions: **[docs/en/getting-started.md](docs/en/getting-started.md)**

## Repository layout

```
.
├── README.md                     ← this file
├── README.zh-CN.md               ← 中文说明
├── docs/
│   ├── en/                       ← hardware description, getting started
│   ├── zh/                       ← 硬件说明、快速上手
│   └── images/
└── hardware/
    ├── project/                  ← LCEDA Pro (EasyEDA Pro) project file (.epro2) — schematic + PCB source
    ├── schematic/                ← schematic (PDF)
    ├── pcb/                      ← PCB drawings (PDF): assembly, dimensions, BOM table
    ├── bom/                      ← BOM (xlsx as exported by LCEDA, CSV)
    └── datasheet/                ← product datasheet V1.0 (中文)
```

To open the design source, install **LCEDA Pro (嘉立创EDA专业版)** and import `hardware/project/ProPrj_ZFOCEVB_LV24_V1_2026-12-07.epro2` (*File → Import → EasyEDA Pro*).

## Documentation

| Document | English | 简体中文 |
| --- | --- | --- |
| Hardware description | [docs/en/hardware.md](docs/en/hardware.md) | [docs/zh/hardware.md](docs/zh/hardware.md) |
| Getting started | [docs/en/getting-started.md](docs/en/getting-started.md) | [docs/zh/getting-started.md](docs/zh/getting-started.md) |
| Product datasheet V1.0 | — | [PDF](hardware/datasheet/ZFOCEVB_LV24_V1_Datasheet_V1.0_zh-CN.pdf) |
| Schematic | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| PCB drawings | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| Bill of materials | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) |

## Status

| | |
| --- | --- |
| Hardware V1.0 | Released — files in this repository |
| Sensorless FOC firmware | Complete |
| Sensored FOC firmware (KTH5502) | In development |
| Firmware and FOTA host tool | Maintained by the author in separate repositories |

## Custom design services

The author provides custom design services based on this platform:

- **Custom PCB design** — adapting this open-source design or creating a new one to your requirements: board outline and connectors, sensing scheme (single / dual / triple shunt), voltage and current class, encoder / RS485 / CAN interfaces, cost-optimised variants for production.
- **Custom software** — porting and tuning the FOC firmware for your motor and board, application-specific control and protection logic, communication protocols, host tools and firmware updates.

👉 Visit **[https://zfoc.cn](https://zfoc.cn)** for more information, or reach out through GitHub.

If you need a production-grade driver module rather than a development board, take a look at the author's **ZF-FOC-CORE** (7 – 32 V, 20 A continuous, motor-parameter auto-identification, firmware OTA, BLE + mini-program tuning) — see the comparison in [docs/en/hardware.md](docs/en/hardware.md#related-product-zf-foc-core).

## License

To be announced. Until a `LICENSE` file is added to this repository, all rights to the hardware design files, documentation and photographs are reserved by the author.

## Author

**HuibaGe (灰粑哥)** — FOC motor-drive designer, focused on open-source FOC hardware and on sensored / sensorless FOC solutions.

- GitHub: [@HuiBaGe](https://github.com/HuiBaGe)
- Website: [https://zfoc.cn](https://zfoc.cn)
