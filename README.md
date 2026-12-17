# QFOCEVB_LV24 — Open-Source FOC Motor Driver Development Board

![MCU](https://img.shields.io/badge/MCU-GD32F303CCT6-2F73BF) ![Input](https://img.shields.io/badge/Input-7--24%20V-2F73BF) ![Output](https://img.shields.io/badge/Output-up%20to%205%20A-2F73BF) ![FOC](https://img.shields.io/badge/FOC-sensorless%20%C2%B7%20sensored-2F73BF) ![EDA](https://img.shields.io/badge/EDA-LCEDA%20Pro%20(%E5%98%89%E7%AB%8B%E5%88%9BEDA%E4%B8%93%E4%B8%9A%E7%89%88)-2F73BF)

**English** | [简体中文](README.zh-CN.md)

> QFOCEVB_LV24 is an open-source hardware FOC (Field-Oriented Control) development board for three-phase PMSM / BLDC motors: 7–24 V input, up to 5 A output, GD32F303 + EG2124A + NC008NDG power stage, three-shunt current sensing, hardware over-current protection and reverse-polarity protection. It is built for learning, teaching and rapid prototyping of **sensorless and sensored FOC**.

<!-- Images are referenced through jsDelivr (cdn.jsdelivr.net/gh/<owner>/<repo>@main/...) so that GitHub serves them through its image proxy (camo.githubusercontent.com): direct links to raw.githubusercontent.com are unreachable on some networks. The image files themselves live in docs/images/. -->

<p align="center">
  <img src="https://cdn.jsdelivr.net/gh/HuiBaGe/QFOCEVB_LV24@main/docs/images/board-top.jpg" alt="QFOCEVB_LV24 board (top view)" width="640">
</p>
<p align="center"><i>QFOCEVB_LV24 V1.0 board, top view</i></p>

## Highlights

- **Hardware and firmware in one repository** — schematic, PCB drawings, the LCEDA Pro (EasyEDA Pro) project file, BOM, datasheet and the sensored FOC firmware source are all here.
- **Sensored and sensorless FOC firmware** — this branch carries the sensored FOC firmware: a KTH5502 magnetic encoder (16-bit, SPI) on PA15 / PB3 / PB4, encoder calibration, speed and position control. The sensorless firmware (sliding-mode observer + PLL, I/F start-up, tag `V0.1`) is on the `main` branch. Both come as Keil MDK and GCC projects.
- **Ready for learning FOC on your own** — the basics — current sampling, current reconstruction and PWM generation — are already debugged, and the firmware calibrates the encoder of a new motor by itself, so you can concentrate on the algorithms. See [Who it is for and what is included](#who-it-is-for-and-what-is-included).
- **Complete signal chain** — three 2 mΩ low-side shunts with 14.24× differential amplifiers (IA, IB, IBUS), bus-voltage and three phase-voltage sensing, NTC board-temperature sensing and an on-board speed potentiometer.
- **Protected power stage** — low-side reverse-polarity protection with a MOSFET (no diode drop), a hardware over-current comparator whose threshold is set by a trim potentiometer, and an RC snubber across every MOSFET.
- **Easy to debug** — 4-pin SWD header, a UART that streams JustFloat waveforms (4 channels at 4 Mbps) to hosts such as VOFA+, a 6-pin PWM header for a logic analyzer, and IA / IB / IBUS test points.
- **Expandable** — every free GPIO on a 2×10 pin 2.54 mm header: UART, SPI, I²C and CAN pins plus 3.3 V power.

## Specifications

| Item | Value |
| --- | --- |
| Input voltage | 7 – 24 V (2S – 5S LiPo, 12 V systems) |
| Max output current | 5 A (make sure the board is adequately cooled) |
| Motor | Three-phase PMSM / BLDC; typically 42-series (NEMA 17 frame) motors, 24 V / 30 W; the defaults of this firmware match a 4-pole-pair motor (1 Ω, 1.5 mH) — for other motors the firmware measures the encoder calibration itself, and the motor parameters are entered in `foc_config.h` |
| MCU | GD32F303CCT6 — Cortex®-M4 @ 120 MHz, 256 KB Flash / 48 KB RAM, LQFP-48 |
| Gate driver | EG2124A three-phase half-bridge driver, 12 V supply, bootstrap high sides |
| Power stage | 6 × NC008NDG NMOS (30 V, 6.4 mΩ) + 1 × NC008NDG for reverse-polarity protection |
| Bus capacitors | 3 × 470 µF / 35 V |
| Current sensing | 3 × 2 mΩ low-side shunts, 3 × TLV9064 differential amplifiers, gain ≈ 14.24, bias 1.65 V → IA, IB, IBUS |
| Voltage sensing | Bus voltage + three phase voltages, 200 kΩ : 10 kΩ dividers (÷ 21) |
| Protection | Low-side reverse-polarity protection; hardware over-current comparator (LM393) with potentiometer-set threshold; NTC board-temperature monitoring |
| PWM | TIMER0 complementary PWM with hardware dead time (20 kHz in the firmware) |
| Position feedback | KTH5502 magnetic encoder (16-bit, 3-wire SPI) on PA15 / PB3 / PB4 via the GPIO header |
| Firmware | Sensored FOC (this branch): encoder calibration, speed and position control, speed-potentiometer control, protections; sensorless FOC on the `main` branch; Keil MDK and GCC projects in `firmware/` |
| Debug & tuning | 4-pin SWD header (J-Link and compatible); UART (3.3 V TTL) streaming JustFloat waveforms (4 channels, 4 Mbps) |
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
  <img src="https://cdn.jsdelivr.net/gh/HuiBaGe/QFOCEVB_LV24@main/docs/images/header-pinout-bottom.png" alt="GPIO header pinout, bottom view" width="420">
</p>
<p align="center"><i>Header pinout printed on the bottom silkscreen (bottom view, V1.0 prototype)</i></p>

The complete MCU pin map, the theory of each circuit and all design formulas are in **[docs/en/hardware.md](docs/en/hardware.md)**.

## Quick start

1. **Power** — connect a 7 – 24 V supply to the `+` (VBAT) and `−` pads. Reversing the supply does not damage the board; exceeding 24 V is not protected against.
2. **Motor** — connect the three phases to the `MA`, `MB`, `MC` pads.
3. **Encoder** — wire the KTH5502 to the GPIO header `H2`: NSS → pin 15 (PA15), SCK → pin 13 (PB3), DATA → pin 11 (PB4), plus 3.3 V and GND.
4. **Over-current threshold** — set it with trimmer `VR1` (see the formula in the hardware documentation).
5. **Debug** — connect a SWD debugger (SWD only — JTAG is disabled because its pins are used by the encoder) to header `U6` (1 GND, 2 SWDIO, 3 SWCLK, 4 3.3 V) and flash the firmware (see [Firmware](#firmware) below).
6. **Tuning** — to watch live waveforms, connect a 3.3 V USB-TTL adapter to `PB6` (TX, H2 pin 7) and `PB7` (RX, H2 pin 5) and open the port in a JustFloat-compatible host such as VOFA+ (4 000 000 baud). The speed is set with the on-board potentiometer `R7`.

Step-by-step instructions: **[docs/en/getting-started.md](docs/en/getting-started.md)**

## Firmware

[`firmware/`](firmware/) contains the **sensored FOC firmware** for the GD32F303 (this branch, `main-sensored-foc`). The rotor position comes from a KTH5502 magnetic encoder on SPI0 (`PA15` / `PB3` / `PB4`), so the motor runs closed loop from standstill — no alignment, no open-loop start-up. The firmware includes an encoder calibration, speed and position control, and streams four waveform channels over UART. Its default parameters were measured on a 4-pole-pair PMSM (Rs ≈ 1 Ω, L ≈ 1.5 mH).

The sensorless FOC firmware (tag `V0.1`: sliding-mode observer with I/F start-up) is on the `main` branch.

### What the firmware does

- **Algorithm** — the encoder is read once per PWM period (20 kHz, centre-aligned, 300 ns dead time) in parallel with the ADC; a second-order PLL derives the speed and the multi-turn position. The current loops run every PWM period; the speed loop, the position loop and the state machine every 1 ms.
- **Encoder calibration** — a small current drags the rotor through one turn and the firmware measures the electrical zero offset, the count direction and the pole pairs itself (about 6 s). The results stay in RAM and are used immediately; enter them in `foc_config.h` to keep them.
- **Control** — d/q current PI loops whose gains come from the motor model, a speed PI with ramps, and a position loop with a trapezoidal profile (multi-turn position in revolutions).
- **Commands** — the on-board potentiometer `R7` (0.5 – 2.5 V maps linearly to the speed range, below 0.4 V the motor stops), the C API, or a request mailbox that a debugger can write without changing the firmware.
- **Protection** — software trips for over-current, bus over-voltage, bus under-voltage, encoder loss, position following error and over-temperature (inverter NTC and internal MCU sensor); the hardware comparator acts through the `TIMER0` break input (PB12); an independent watchdog resets the MCU if the main loop stalls. Faults are latched and reported as a fault code.
- **Waveform output** — `USART0` (PB6 TX, PB7 RX) streams four channels as JustFloat frames at 4 000 000 baud — `ia`, `ib`, `ic` and `theta_e_rad` — for serial plotters such as VOFA+.
- **Diagnostics** — the run-time state (`g_motor_ctrl`, `g_kth5502`, `g_speed_pot`, `g_adc_meas`) is held in `volatile` variables, so it can be watched in a debugger or sampled with J-Scope.

### Software structure

```text
firmware/
├── Template/
│   ├── main.c, gd32f30x_it.c, systick.c   ← application entry, interrupt handlers, time base
│   ├── app/                 ← application layer: app, app_dev (UART DMA queues, scope frames, break handler),
│   │                           app_request (request mailbox), speed_pot, systime
│   ├── foc/                 ← control layer: motor_ctrl (state machine, cascaded loops), foc_enc (encoder tracking),
│   │                           foc_enc_calib (encoder calibration), foc_pi, foc_svpwm, foc_transform,
│   │                           foc_math and foc_config.h — all motor and algorithm parameters
│   ├── src/board/           ← board layer: ZF_EVB_L24V1 (pins, PWM, ADC, UART, encoder SPI0), adcMeas, NTC table
│   ├── src/encoder/         ← KTH5502 driver (3-wire SPI on SPI0: PA15 / PB3 / PB4)
│   ├── Keil5_project/       ← Keil MDK project (ARM Compiler 6) and J-Link user tools
│   └── GCC_project/         ← Makefile, linker script, startup file, build.bat / download.bat
└── Firmware/                ← driver layer: GD32F30x standard peripheral library and CMSIS
```

### Commissioning motor and measured results

The sensored firmware was commissioned on a **4-pole-pair PMSM**; the defaults in `foc_config.h` match it:

| Parameter | `foc_config.h` default |
| --- | --- |
| Pole pairs `MOTOR_POLE_PAIRS` | 4 (from the encoder calibration) |
| Phase resistance `MOTOR_RESISTANCE_OHM` | 1.0 Ω |
| Inductance `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 1.46 mH / 1.44 mH |
| Flux linkage `MOTOR_FLUX_LINKAGE_WB` | 6.5 × 10⁻³ Wb |
| Rotor inertia `MOTOR_ROTOR_INERTIA_KG_M2` | 0 — to be filled in by the user (only the acceleration feed-forward uses it) |

Measured on this motor with this board (12 V bus, 2026-12-15):

| Check | Result |
| --- | --- |
| Encoder calibration | 4 pole pairs, direction +1, offset 3.71 rad (two runs: 3.689 / 3.725 rad) |
| Speed control | ±600 rpm and 1000 rpm: steady-state error below 3 rpm, mean d-axis current below 0.005 A |
| Position control | 5 revolutions in about 0.7 s, residual below 1° (mechanical) |
| Encoder link | 20 kHz frames, 0 bad frames in 190 000 frames (final test) |

**Another motor** is commissioned the same way: wire the encoder, run the encoder calibration from a debugger through the request mailbox, enter the pole pairs, the encoder direction and offset, Rs, Ld and Lq in `foc_config.h`, and tune the loops — see the [firmware guide](docs/en/firmware.md#5-commissioning-a-new-motor). **The 3505 motor is still recommended as the companion motor for the board** — it is the reference motor of the sensorless firmware on `main` (9 pole pairs, 0.083 Ω, 30 µH). It has not been verified with the sensored firmware of this branch yet.

### Build, flash and configure

| What | How |
| --- | --- |
| Build with Keil MDK | Open `firmware/Template/Keil5_project/Project.uvprojx` (target `GD32F303_FOC`, ARM Compiler 6, GigaDevice GD32F30x DFP), build, then download with your debugger |
| Build with GCC | Run `firmware/Template/GCC_project/build.bat` (arm-none-eabi-gcc + GNU make); `build.bat flash` programs the hex with a J-Link. Guide (中文): [GCC_project/README.md](firmware/Template/GCC_project/README.md) |
| Wire the encoder | KTH5502 on `H2`: NSS → pin 15 (PA15), SCK → pin 13 (PB3), DATA → pin 11 (PB4), plus 3.3 V and GND. The debugger must use SWD — JTAG is disabled because its pins are used by the encoder |
| Adapt to your motor | Run the encoder calibration, then enter the pole pairs, the encoder direction and offset, Rs, Ld and Lq in `firmware/Template/foc/foc_config.h` |
| Control from a debugger | Write `g_app_request` (`op`, `arg0`): speed, position, calibration — see the [firmware guide](docs/en/firmware.md#6-request-mailbox-controlling-the-motor-from-a-debugger) |
| Speed potentiometer | Below 0.4 V: motor stopped and latched faults cleared; from 0.5 V: motor running; 0.5 – 2.5 V maps linearly to the speed range |

Both projects are configured for `GD32F303RC` (256 KB Flash / 48 KB RAM, the same memory size as the board's GD32F303CCT6). Code comments are partly bilingual (Chinese / English) and partly Chinese only; the GCC guide is in Chinese.

### Fault codes

`g_motor_ctrl.fault` is a bit mask. A latched fault makes the user LED blink at 5 Hz; turning the potentiometer below 0.4 V (or mailbox `op = 1`) clears it. If the motor does not start and no fault is latched, `g_motor_ctrl.start_refused` says why (1 = encoder not calibrated, 2 = no valid encoder reading).

| Code | Meaning | Typical action |
| --- | --- | --- |
| `0x01` | Over-current / hardware break | Check the phase order, lower the current-loop bandwidth, check `PROTECT_OVERCURRENT_TRIP_A` and the trimmer `VR1` |
| `0x02` / `0x04` | Bus over-voltage / under-voltage | Check the supply, or reduce the deceleration (regeneration raises the bus voltage) |
| `0x08` | Encoder lost | Check the encoder wiring and its 3.3 V supply; see `g_kth5502.flags` |
| `0x10` | Position following error | Lower the position profile's speed or acceleration, check `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | Over-temperature | Check the cooling; see `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

Encoder calibration, commissioning a new motor and the request mailbox are described step by step in **[docs/en/firmware.md](docs/en/firmware.md)**.

## Repository layout

```
.
├── README.md                     ← this file
├── README.zh-CN.md               ← 中文说明
├── docs/
│   ├── en/                       ← hardware description, getting started, firmware guide
│   ├── zh/                       ← 硬件说明、快速上手、固件指南
│   └── images/
├── firmware/
│   ├── Template/                 ← application, FOC control, board code, Keil MDK and GCC projects
│   └── Firmware/                 ← GD32F30x standard peripheral library and CMSIS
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
| Firmware guide (algorithm, commissioning, fault codes) | [docs/en/firmware.md](docs/en/firmware.md) | [docs/zh/firmware.md](docs/zh/firmware.md) |
| Firmware GCC build & flash guide | — | [firmware/Template/GCC_project/README.md](firmware/Template/GCC_project/README.md) |
| Product datasheet V1.0 | — | [PDF](hardware/datasheet/ZFOCEVB_LV24_V1_Datasheet_V1.0_zh-CN.pdf) |
| Schematic | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| PCB drawings | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) | [PDF](hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf) |
| Bill of materials | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) | [CSV](hardware/bom/ZFOCEVB_LV24_BOM.csv) |

## Status

| | |
| --- | --- |
| Hardware V1.0 | Released — files in this repository |
| Sensorless FOC firmware | Released — tag `V0.1` on the `main` branch |
| Sensored FOC firmware (KTH5502) | On this branch (`main-sensored-foc`): encoder calibration, speed and position control — the control loops verified on the board with a 4-pole-pair motor |
| FOTA host tool | Not yet published; the released firmware streams JustFloat waveforms that any compatible host can display |

## Who it is for and what is included

QFOCEVB_LV24 is meant for people who enjoy learning FOC and want to study it on their own — for self-study, FOC algorithm debugging and rewriting the algorithms.

- **Already debugged** — the basics, i.e. current sampling, current reconstruction and PWM generation, are debugged in the firmware and perform well, so you can focus on the algorithms.
- **Not included** — no FOC tutorials, FOC training or code walkthroughs are offered.

## Custom design services

The author provides custom design services based on this platform:

- **Custom PCB design** — adapting this open-source design or creating a new one to your requirements: board outline and connectors, sensing scheme (single / dual / triple shunt), voltage and current class, encoder / RS485 / CAN interfaces, cost-optimised variants for production.
- **Custom software** — porting and tuning the FOC firmware for your motor and board, application-specific control and protection logic, communication protocols, host tools and firmware updates.

👉 Visit **[https://zfoc.cn](https://zfoc.cn)** for more information, or reach out through GitHub.

If you need a production-grade driver module rather than a development board, take a look at the author's **ZF-FOC-CORE** (7 – 32 V, 20 A continuous, motor-parameter auto-identification, firmware OTA, BLE + mini-program tuning) — see the comparison in [docs/en/hardware.md](docs/en/hardware.md#related-product-zf-foc-core).

## License

To be announced. Until a `LICENSE` file is added to this repository, all rights to the hardware design files, firmware, documentation and photographs are reserved by the author. The firmware bundles third-party code under the BSD 3-clause license (GigaDevice GD32F30x firmware library, Arm CMSIS); its license notices are retained in the source files.

## Author

**HuibaGe (灰粑哥)** — FOC motor-drive designer, focused on open-source FOC hardware and on sensored / sensorless FOC solutions.

- GitHub: [@HuiBaGe](https://github.com/HuiBaGe)
- Website: [https://zfoc.cn](https://zfoc.cn)
