# QFOCEVB_LV24 — Hardware description

[← Back to README](../../README.md) | [中文版](../zh/hardware.md)

This document describes how the QFOCEVB_LV24 V1.0 hardware works: every function block, the complete pin map, the design formulas you need when writing firmware, and the PCB and mechanical data. All values below are taken from the schematic and the BOM in this repository.

![Schematic overview](../images/schematic.png)

*Overview of the schematic — the full-size drawing is [hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf](../../hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf).*

## Contents

1. [Design files](#1-design-files)
2. [Power supply](#2-power-supply)
3. [Gate driver and inverter](#3-gate-driver-and-inverter)
4. [Current sensing](#4-current-sensing)
5. [Voltage and temperature sensing](#5-voltage-and-temperature-sensing)
6. [Hardware over-current protection](#6-hardware-over-current-protection)
7. [MCU](#7-mcu)
8. [Pin map](#8-pin-map)
9. [PCB and mechanics](#9-pcb-and-mechanics)
10. [Notes for firmware developers](#10-notes-for-firmware-developers)
11. [Related product: ZF-FOC-CORE](#related-product-zf-foc-core)
12. [Revision history](#12-revision-history)

## 1. Design files

| File | Content |
| --- | --- |
| `hardware/project/ProPrj_ZFOCEVB_LV24_V1_2026-12-07.epro2` | LCEDA Pro (嘉立创EDA专业版) project — schematic + PCB source, editor version 4.1.126 |
| `hardware/schematic/SCH_ZFOCEVB_LV24_V1_2026-12-07.pdf` | Schematic, page `MAIN`, V1.0 |
| `hardware/pcb/PCB_ZFOCEVB_LV24_V1_2026-12-07.pdf` | PCB drawings: top assembly, dimensioned top view, BOM table |
| `hardware/bom/BOM_ZFOCEVB_LV24_ZFOCEVB_LV24_V1_2026-12-07.xlsx` | BOM as exported by LCEDA Pro |
| `hardware/bom/ZFOCEVB_LV24_BOM.csv` | The same BOM as CSV (46 line items, 147 components, LCSC part numbers) |
| `hardware/datasheet/ZFOCEVB_LV24_V1_Datasheet_V1.0_zh-CN.pdf` | Product datasheet V1.0 (Chinese) |

To open the project source, install **LCEDA Pro** and use *File → Import → EasyEDA Pro* (文件 → 导入 → 嘉立创EDA专业版).

## 2. Power supply

```text
Power input “+” (VBAT, 7 – 24 V) ──┬── inverter (Q2 … Q7)
                                  ├── LM317 (U3) ── 12 V ── EG2124A gate driver, bootstrap diodes
                                  │                 └──── HT7533-1 (U2) ── 3.3 V (VCC) ── MCU, op-amps, comparator
Power input “−” (GND-X) ── Q1 (NMOS, reverse-polarity protection) ── GND-P (board ground)
```

### 2.1 Reverse-polarity protection

The protection sits in the ground return path ("low-side"): Q1 (NC008NDG) is connected with its **drain to the `−` input pad** (GND-X) and its **source to the board ground** (GND-P). Its gate is tied to VBAT through R1 (10 kΩ), pulled to the source by R4 (100 kΩ) and clamped by D4 (BZT52C12S, 12 V zener).

- **Correct polarity** — the gate is positive with respect to the source, Q1 turns fully on and carries the return current through its 6.4 mΩ channel (about 32 mV drop at 5 A) instead of its body diode.
- **Reversed polarity** — the gate is at or below the source potential, Q1 stays off and its body diode blocks. The board does not start and is not damaged.

The protection covers reverse connection only; **over-voltage above 24 V is not protected against.**

### 2.2 12 V rail

U3 (LM317AG, TO-252) generates the `12V` rail from VBAT:

`V_out = 1.25 V × (1 + R3 / R2) = 1.25 V × (1 + 3.3 kΩ / 390 Ω) ≈ 11.8 V`

C5 (1 µF) filters the input and C2 (2.2 µF) the output. The 12 V rail supplies the EG2124A gate driver and charges the three bootstrap capacitors through D1 – D3.

### 2.3 3.3 V rail

U2 (HT7533-1, SOT-89) steps the 12 V rail down to the `VCC` (3.3 V) rail that supplies the MCU, the op-amps, the comparator, the potentiometers and the LEDs. Input: C6 4.7 µF + C7 100 nF; output: C3 10 µF + C4 100 nF.

The 3.3 V pins of the GPIO header are fed from this rail. **The total current drawn from the header must not exceed 30 mA**, otherwise the op-amp bias voltage (and therefore the current measurement) loses accuracy.

## 3. Gate driver and inverter

### 3.1 Gate driver

U4 (EG2124A, TSSOP-20) is a three-phase half-bridge gate driver. Its six logic inputs are driven directly by the MCU:

| Phase | High-side input | Low-side input | High-side output | Low-side output | Bootstrap |
| --- | --- | --- | --- | --- | --- |
| A | `HA` (HIN1) | `LA` (LIN1) | `GHA` | `GLA` | D1 + C8 (470 nF) |
| B | `HB` (HIN2) | `LB` (LIN2) | `GHB` | `GLB` | D2 + C12 (470 nF) |
| C | `HC` (HIN3) | `LC` (LIN3) | `GHC` | `GLC` | D3 + C13 (470 nF) |

The driver runs from the 12 V rail (C14 2.2 µF + C15 100 nF), which gives the NC008NDG MOSFETs a low on-resistance. The high sides are supplied by bootstrap capacitors recharged from the 12 V rail through D1 – D3 (1N4148WT).

### 3.2 Inverter

| Phase | High-side MOSFET | Low-side MOSFET | Phase output |
| --- | --- | --- | --- |
| A | Q2 | Q3 | `MA` |
| B | Q4 | Q5 | `MB` |
| C | Q6 | Q7 | `MC` |

All six MOSFETs are NC008NDG NMOS (30 V, 6.4 mΩ, TDSON-8). Each MOSFET has its own gate network and snubber:

| Element | Value | Purpose |
| --- | --- | --- |
| Turn-on resistor | 22 Ω (R14, R22, R28, R40, R52, R57) | Controls the switching-on speed |
| Turn-off path | 1N4148WT (D5 – D10) + 10 Ω (R13, R20, R27, R33, R49, R56) | Faster switch-off than switch-on |
| Gate–source capacitor | 2.2 nF (C20, C24, C33, C37, C43, C46) | Keeps the MOSFET firmly off when the driver is not active |
| Gate pull-down | 100 kΩ (R16, R23, R29, R42, R55, R59) | Defines the gate potential at power-up |
| RC snubber | 1 Ω + 2.2 nF across drain–source | Damps voltage spikes; adjust to your own phase-voltage waveform |

Three 470 µF / 35 V electrolytic capacitors (C9 – C11) buffer the DC bus.

## 4. Current sensing

### 4.1 Topology

The three low-side MOSFET sources are connected to three separate nodes — GNDA (phase A), GNDB (phase B) and GNDN (phase C) — which are linked to the board ground GND-P by three 2 mΩ shunt resistors (2512):

```text
GNDA ──[ R50  2 mΩ ]──┐
GNDB ──[ R62  2 mΩ ]──┤ GNDN ──[ R37  2 mΩ ]── GND-P
                      ┘
```

| Amplifier (U1, TLV9064) | Measures | Output signal | MCU pin |
| --- | --- | --- | --- |
| U1.1 | Voltage across R50 | `OPIA` = phase-A low-side current **IA** | PA1 (ADC IN1) |
| U1.2 | Voltage across R62 | `OPIB` = phase-B low-side current **IB** | PA2 (ADC IN2) |
| U1.3 | Voltage across R37 | `OPIBUS` = sum of the three low-side currents | PA0 (ADC IN0) |
| U1.4 | VCC / 2 (R19 = R25 = 10 kΩ) | `VREF` = 1.65 V bias | — |

Because R37 carries the sum of all three low-side currents, the third phase current is obtained arithmetically:

`IC = IBUS − IA − IB`

GNDA, GNDB and GNDN are also connected to GND-P through the 0 Ω links R8, R9 and R11.

### 4.2 Transfer function

Each amplifier is a differential amplifier built from 47 kΩ / 3.3 kΩ resistors with a 3.3 pF feedback capacitor (C36, C42, C47):

- Gain: `G = 47 kΩ / 3.3 kΩ ≈ 14.24`
- Bias: `VREF = 3.3 V / 2 = 1.65 V`

`V_out = 1.65 V + 14.24 × 2 mΩ × I = 1.65 V + 28.5 mV / A × I`

| Current | Amplifier output |
| --- | --- |
| −5 A | 1.508 V |
| 0 A | 1.650 V |
| +5 A | 1.792 V |

To convert an ADC reading back to a current: `I [A] = (V_ADC − 1.65 V) / 0.02848`.

## 5. Voltage and temperature sensing

| Signal | Divider / network | Ratio | MCU pin | Description |
| --- | --- | --- | --- | --- |
| `AVSUP` | R6 200 kΩ : R12 10 kΩ, C17 100 nF | ÷ 21 | PB1 (ADC IN9) | Bus voltage |
| `AMA` | R34 200 kΩ : R44 10 kΩ | ÷ 21 | PA4 (ADC IN4) | Phase A voltage |
| `AMB` | R35 200 kΩ : R45 10 kΩ | ÷ 21 | PA5 (ADC IN5) | Phase B voltage |
| `AMC` | R36 200 kΩ : R46 10 kΩ | ÷ 21 | PA6 (ADC IN6) | Phase C voltage |
| `ANTC` | R18 10 kΩ pull-up, R21 NTC 10 kΩ to GND, C21 10 nF | — | PA7 (ADC IN7) | Board temperature (NCP15XH103F03RC) |
| `ASPEED` | Wiper of speed potentiometer R7 (5 kΩ) across 3.3 V / GND | — | PB0 (ADC IN8) | Speed setting |

Voltage conversion: `V = 21 × V_ADC` (a 24 V bus reads about 1.14 V).

## 6. Hardware over-current protection

```text
OPIBUS ──[ R67 1 kΩ ]── IN+ of LM393 (U7)      IN− ← AOCS (wiper of trimmer VR1)
                                 OUT (open collector, R66 47 kΩ pull-up to 3.3 V) = OCI
OCI ──[ R65 1 kΩ ]── BRKI ── PB12 of the MCU
```

- The comparator monitors `OPIBUS`, i.e. the **sum of the three low-side currents**.
- The threshold is set with the 10 kΩ trimmer VR1 (fed from 3.3 V through Schottky diode D11). The trimmer voltage is also routed to the MCU as `AOCS` (PA3), so the firmware can read the configured threshold.
- In the normal state the comparator output sinks `OCI` to ground, so **BRKI (PB12) is low**. When the current exceeds the threshold the output is released and `OCI` is pulled up by R66, so **BRKI goes high** — the signal is **active high**.

Threshold current: `I_trip = (V_AOCS − 1.65 V) / 0.02848` — for example `V_AOCS = 1.94 V` corresponds to a trip level of about 10 A.

> **Mandatory in firmware:** an over-current signal on PB12 must switch off all PWM outputs immediately. The reference firmware in this repository uses PB12 as the `TIMER0` break input (`BKIN`, active high): the timer hardware disables the six PWM outputs by itself, and the break interrupt — at the highest priority — latches an over-current fault. Keep this mechanism whenever you modify the firmware — it is what protects the power stage.

The NTC signal `ANTC` can be used for over-temperature monitoring in software.

## 7. MCU

| Item | Implementation |
| --- | --- |
| MCU | U5, GD32F303CCT6 (Cortex®-M4, 120 MHz, 256 KB Flash, 48 KB RAM, LQFP-48) |
| Clock | 8 MHz crystal X1 with C16 / C18 (20 pF) and R10 (1 MΩ) |
| Reset | `REST` (NRST) pulled up by R26 10 kΩ, C31 100 nF to GND |
| BOOT0 | Tied to GND — the MCU always starts from the main flash |
| SWD | `SWDIO` (PA13) with 10 kΩ pull-up R43, `SWCLK` (PA14) |
| Power LED | LED1, fed from 3.3 V through R5 10 kΩ — lights as soon as the board is powered (deliberately soft) |
| User LED | PC13 → 10 kΩ → LED → GND; on when PC13 is high. Designators: **LED3 + R68 on the schematic, LED2 + R17 on the PCB and in the BOM** |

## 8. Pin map

### 8.1 MCU pin map (U5, GD32F303CCT6)

| U5 pin | Port | Net | Function on this board | ADC | Available on |
| --- | --- | --- | --- | --- | --- |
| 1 | VBAT | VCC | Backup supply, tied to 3.3 V | | |
| 2 | PC13 | LED | User LED | | |
| 3 | PC14 | PC-14 | GPIO (OSC32 pin) | | H2 pin 10 |
| 4 | PC15 | PC-15 | GPIO (OSC32 pin) | | H2 pin 8 |
| 5 | PD0 | OSIN | 8 MHz crystal | | |
| 6 | PD1 | OSOUT | 8 MHz crystal | | |
| 7 | NRST | REST | Reset | | |
| 10 | PA0 | OPIBUS | Low-side current sum (IBUS) | IN0 | TP `IBUS` |
| 11 | PA1 | OPIA | Phase-A current (IA) | IN1 | TP `IA` |
| 12 | PA2 | OPIB | Phase-B current (IB) | IN2 | TP `IB` |
| 13 | PA3 | AOCS | Over-current threshold (trimmer VR1) | IN3 | |
| 14 | PA4 | AMA | Phase-A voltage | IN4 | |
| 15 | PA5 | AMB | Phase-B voltage | IN5 | |
| 16 | PA6 | AMC | Phase-C voltage | IN6 | |
| 17 | PA7 | ANTC | NTC board temperature | IN7 | |
| 18 | PB0 | ASPEED | Speed potentiometer | IN8 | |
| 19 | PB1 | AVSUP | Bus voltage | IN9 | |
| 20 | PB2 | PB-2 | GPIO | | H2 pin 12 |
| 21 | PB10 | PB10_U2TXI2C1SCL | USART2_TX / I2C1_SCL | | H2 pin 6 |
| 22 | PB11 | PB11_U2RXI2C1SDA | USART2_RX / I2C1_SDA | | H2 pin 4 |
| 25 | PB12 | BRKI | Over-current comparator output (TIMER0_BKIN / EXTI12) | | |
| 26 | PB13 | LA | PWM phase A, low side (TIMER0_CH0N) | | H1 pin 1 |
| 27 | PB14 | LB | PWM phase B, low side (TIMER0_CH1N) | | H1 pin 3 |
| 28 | PB15 | LC | PWM phase C, low side (TIMER0_CH2N) | | H1 pin 5 |
| 29 | PA8 | HA | PWM phase A, high side (TIMER0_CH0) | | H1 pin 2 |
| 30 | PA9 | HB | PWM phase B, high side (TIMER0_CH1) | | H1 pin 4 |
| 31 | PA10 | HC | PWM phase C, high side (TIMER0_CH2) | | H1 pin 6 |
| 32 | PA11 | PA11_CANTX | CAN0_RX (see note below) | | H2 pin 19 |
| 33 | PA12 | PA12_CANRX | CAN0_TX (see note below) | | H2 pin 17 |
| 34 | PA13 | SWDIO | SWD data | | U6 pin 2 |
| 37 | PA14 | SWCLK | SWD clock | | U6 pin 3 |
| 38 | PA15 | PA15_SPINSS | SPI0_NSS | | H2 pin 15 |
| 39 | PB3 | PB3_SPICLK | SPI0_SCK | | H2 pin 13 |
| 40 | PB4 | PB4_SPIMISO | SPI0_MISO | | H2 pin 11 |
| 41 | PB5 | PB5_SPIMOSI | SPI0_MOSI | | H2 pin 9 |
| 42 | PB6 | PB6_U0TX | USART0_TX | | H2 pin 7 |
| 43 | PB7 | PB7_U0RX | USART0_RX | | H2 pin 5 |
| 44 | BOOT0 | GND-P | Tied to GND | | |
| 45 | PB8 | PB8_I2C0SCL | I2C0_SCL | | H2 pin 16 |
| 46 | PB9 | PB9_I2C0SDA | I2C0_SDA | | H2 pin 14 |
| 8, 23, 35, 47 | VSS | GND-P | Ground (VSSA, VSS_1 – VSS_3) | | |
| 9, 24, 36, 48 | VDD | VCC | 3.3 V supply | | |

> **Note on the CAN pins:** the net labels on the schematic are named `PA12_CANRX` and `PA11_CANTX`, but per the GD32F303 datasheet **PA11 is CAN0_RX and PA12 is CAN0_TX**. Always refer to the port pin.

### 8.2 GPIO header H2

Seen from the top of the board, pin 1 is the **upper-left** pin — the end next to the speed potentiometer. Odd pins are the outer column (next to the board edge), even pins the inner column. Pitch: 2.54 mm.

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

GPIO signals are **3.3 V** — do not apply voltages above the MCU's rating.

### 8.3 SWD header U6

Located at the bottom edge of the board. 2.54 mm pitch; from left to right in the top view:

| Pin | Signal | Description |
| --- | --- | --- |
| 1 | GND | Ground |
| 2 | SWDIO | SWD data (PA13) |
| 3 | SWCLK | SWD clock (PA14) |
| 4 | VCC | 3.3 V rail — use it as the target-voltage sense input of your debugger |

### 8.4 PWM header H1

All six logic-level gate signals between the MCU and the gate driver are brought out (2.54 mm pitch), so a logic analyzer can check the PWM waveforms and the dead time.

| Pin | Signal | Function | Pin | Signal | Function |
| --- | --- | --- | --- | --- | --- |
| 1 | LA | Phase A, low-side PWM (PB13) | 2 | HA | Phase A, high-side PWM (PA8) |
| 3 | LB | Phase B, low-side PWM (PB14) | 4 | HB | Phase B, high-side PWM (PA9) |
| 5 | LC | Phase C, low-side PWM (PB15) | 6 | HC | Phase C, high-side PWM (PA10) |

In the top view the `HABC` row (pins 2 / 4 / 6) is above the `LABC` row (pins 1 / 3 / 5); the columns are phase A, B, C from left to right.

### 8.5 Power and motor pads

| Pad | Net | Description |
| --- | --- | --- |
| `+` | VBAT | Power input positive, 7 – 24 V |
| `−` | GND-X | Power input negative (before the reverse-polarity MOSFET) |
| `MA`, `MB`, `MC` | Phase outputs | Motor phases |

These are through-hole pads with 3.1 mm holes. In the top view the power pads are on the top edge and the motor pads on the right edge, **MC at the top and MA at the bottom**. Large 4.5 mm square solder pads on the bottom side (3 × VBAT, 1 × GND, 3 × phase) allow thick wires to be soldered directly.

### 8.6 Test points, potentiometers and LEDs

| Item | Designator | Description |
| --- | --- | --- |
| Test points `IA`, `IB`, `IBUS` | — | Amplified current signals (`OPIA`, `OPIB`, `OPIBUS`) on 0.9 mm holes, bottom edge of the board; GND test holes are placed right next to them |
| Speed potentiometer | R7 | 5 kΩ, wiper → `ASPEED` (PB0) |
| Over-current trimmer | VR1 | 10 kΩ, wiper → `AOCS` (PA3) |
| Power LED | LED1 | On whenever the board is powered |
| User LED | LED2 (schematic: LED3) | Controlled by PC13 |

For current-waveform measurements, connect the probe tip to the signal test point and the ground spring of the probe to the adjacent GND hole — a short ground spring instead of a long ground clip noticeably reduces switching noise.

## 9. PCB and mechanics

| Item | Value |
| --- | --- |
| Board size | 73.0 × 46.0 mm |
| Mounting holes | 4 × M3, pattern 66.0 × 39.0 mm |
| Layer stack | 4 layers, about 1.6 mm: outer layers 1 oz (35 µm) copper, inner layers 0.5 oz (15 µm) copper, 1.1 mm core, two 7628 prepreg layers |
| Inner layers | Used mainly as ground planes, with a 3.3 V area on Inner 1 |
| Component side | All components are on the top side |

![PCB top view with dimensions](../images/pcb-top.png)

![Dimensions](../images/board-dimensions.png)

## 10. Notes for firmware developers

- **PWM** — use `TIMER0` channel 0 / 1 / 2 in complementary mode: CH0 – CH2 drive the high sides (`HA`, `HB`, `HC` on PA8 – PA10), CH0N – CH2N drive the low sides (`LA`, `LB`, `LC` on PB13 – PB15). Dead time is generated by the timer. The default PWM frequency of the author's firmware is 20 kHz.
- **Current sampling** — the shunts are in the low-side legs, so sample `OPIA`, `OPIB` and `OPIBUS` while the low-side MOSFETs are conducting (for example with an ADC trigger from the timer at the centre of the PWM period). The third phase current is `IC = IBUS − IA − IB`.
- **Conversions** — `I [A] = (V_ADC − 1.65) / 0.02848`; `V_bus [V] = 21 × V_ADC`.
- **Over-current** — PB12 (`BRKI`) goes high when the comparator trips. The reference firmware enables the `TIMER0` break input on this pin (`BKIN`, `TIMER_BREAK_POLARITY_HIGH`, input pull-down), so the timer hardware switches the PWM off immediately and the break interrupt latches an over-current fault.
- **UART** — `USART0`: TX on PB6 (H2 pin 7), RX on PB7 (H2 pin 5), 3.3 V TTL levels. The sensored FOC firmware streams four JustFloat channels (`ia`, `ib`, `ic`, `theta_e_rad`) on this port at 4 000 000 baud.
- **Encoder (sensored FOC)** — the KTH5502 magnetic encoder is wired to the GPIO header: 3.3 V (H2 pin 1 or 18), GND (pin 3 or 20), and SPI0 in 3-wire mode — NSS PA15 (pin 15), SCK PB3 (pin 13), DATA on PB4 (pin 11); the chip's SDI and SDO share one line, so MOSI (PB5) is not used. The chip also supports I²C0 (SCL PB8, pin 16; SDA PB9, pin 14), which the firmware of this repository does not use.
- **Speed setting** — read the potentiometer on PB0 (`ASPEED`); the firmware maps 0.5 – 2.5 V linearly to the speed range and stops the motor below 0.4 V.
- **SPI0 and I²C0** use the remapped pin positions of the GD32F303 (PB3 – PB5 / PA15 and PB8 / PB9).

## Related product: ZF-FOC-CORE

QFOCEVB_LV24 is a development board for research and learning. If you need the following production-grade features, take a look at the author's **ZF-FOC-CORE** driver module:

| Feature | QFOCEVB_LV24 (development board) | ZF-FOC-CORE (product module) |
| --- | --- | --- |
| Positioning | Open-source board for learning and development | Production-grade driver module |
| Input voltage | 7 – 24 V | 7 – 32 V |
| Output current | 5 A | 20 A continuous / 40 A peak |
| FOC firmware | Open source (sensorless released as V0.1; sensored on the branch `main-sensored-foc`) | Commercial firmware |
| Sensored FOC (encoder) | KTH5502 on the GPIO header (3-wire SPI): encoder calibration, speed and position control | Sensorless |
| Start against wind-milling | — | Supported |
| Phase-loss / stall / bus-current limiting | — | Supported |
| Firmware OTA update | — | Supported (mini-program firmware centre, AES128) |
| BLE + mini-program tuning and waveforms | — | Supported |
| Hardware over-current protection | Comparator, threshold adjustable by trimmer | 100 A, shut-off < 1 µs |
| Speed control | Potentiometer | UART / PWM / analogue signal |
| RS485 / CAN | Pins on the GPIO header | — |
| GPIO expansion header | 2×10 pin 2.54 mm | — |
| Board-temperature monitoring | NTC | NTC |

## 12. Revision history

| Version | Date | Description |
| --- | --- | --- |
| Hardware V1.0 | 2026-12-07 | First open-source release of the schematic and PCB |
| Datasheet V1.0 | 2026-09-20 | Product datasheet (Chinese) |
| Firmware V0.1 | 2026-12-08 | Sensorless FOC firmware (source, Keil MDK and GCC projects); documentation aligned with the firmware — `BRKI` corrected to active high |
| Sensored firmware | 2026-12-15 | Sensored FOC firmware on the branch `main-sensored-foc` (KTH5502 on SPI0, encoder calibration, speed and position control); encoder wiring of the documentation changed to 3-wire SPI |
| Docs | 2026-12-09 | Project renamed to **QFOCEVB_LV24** (rebranding): repository, documentation and image links updated. The files under `hardware/` and the firmware source keep their existing names until the next export and firmware release. Reference motor (3505) of the firmware documented, with the companion-motor recommendation and the statement of who the board is for and what is not included |

Notes for V1.0:

- The CAN net labels on the schematic (`PA12_CANRX`, `PA11_CANTX`) do not match the pin functions of the GD32F303 — PA11 is CAN0_RX and PA12 is CAN0_TX.
- The user LED and its resistor are labelled `LED3` / `R68` in the schematic and `LED2` / `R17` in the PCB and BOM.
- The photographs in the documentation show an early prototype; the silkscreen designators of the V1.0 files may differ.
