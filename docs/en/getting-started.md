# Getting started with QFOCEVB_LV24

[← Back to README](../../README.md) | [中文版](../zh/getting-started.md)

## 1. What you need

| Item | Description |
| --- | --- |
| QFOCEVB_LV24 board | Hardware V1.0 |
| DC power supply | 7 – 24 V (2S – 5S LiPo or a 12 V adapter); a current-limited lab supply is recommended |
| Motor | Three-phase PMSM / BLDC, typically a 42-series (NEMA 17 frame) 24 V / 30 W motor; the companion 3505 motor is recommended — the firmware defaults match it |
| SWD debugger | J-Link or compatible, 4-wire SWD |
| USB-TTL adapter | 3.3 V levels, for the UART waveform stream (4 000 000 baud) |
| Host software | Any JustFloat-compatible serial plotter, for example VOFA+ — live waveforms |
| Magnetic encoder (optional) | KTH5502 (16-bit, SPI / I²C) for sensored FOC (in development) |

## 2. Board map

![PCB top view](../images/pcb-top.png)

| Connector / part | Position (top view) | Description |
| --- | --- | --- |
| `+` / `−` power pads | Top edge, centre | Power input 7 – 24 V; `+` = VBAT, `−` = GND |
| `MA` / `MB` / `MC` | Right edge — MC, MB, MA from top to bottom | Motor phases |
| `U6` SWD header (1×4) | Bottom edge, left of centre | From left to right: 1 GND, 2 SWDIO, 3 SWCLK, 4 3.3 V |
| `H2` GPIO header (2×10) | Left edge, pin 1 at the top end (next to the speed potentiometer) | UART / SPI / I²C / CAN plus 3.3 V and GND — see the [hardware description](hardware.md#82-gpio-header-h2) |
| `H1` PWM header (2×3) | Centre-left | The six PWM logic signals, for a logic analyzer |
| `R7` speed potentiometer | Top-left corner | Sets the speed with the knob |
| `VR1` over-current trimmer | Bottom-left corner | Sets the hardware over-current threshold |
| Test points `IBUS` `IB` `IA` | Bottom edge, centre | Amplified current signals, with GND holes next to them |
| Power LED / user LED | Left, middle | On when powered / controlled by PC13 |

## 3. First power-up

1. **Do not connect the motor yet.** Check with a multimeter that there is no short between `+` and `−`.
2. Set the supply's current limit to about 100 mA and connect it to the `+` (VBAT) and `−` pads. Reversing the supply does not damage the board.
3. The power LED lights up. Its series resistor is 10 kΩ, so the brightness is **deliberately soft** — look closely in a bright room.
4. Optionally measure the 12 V rail at the output of the LM317 (U3) and the 3.3 V rail at the output of the HT7533 (U2).
5. **Never exceed 24 V** — the reverse-polarity protection does not protect against over-voltage.

## 4. Flashing firmware (SWD)

Connect the debugger to `U6`:

| Debugger | U6 pin |
| --- | --- |
| GND | 1 |
| SWDIO | 2 |
| SWCLK | 3 |
| VTref (target-voltage sense) | 4 |

Power the board from its own supply and use pin 4 only as the debugger's target-voltage sense input; do not power the whole board from the debugger through pin 4 unless you know what you are doing. `BOOT0` is tied to ground on the board, so the MCU always starts from the main flash.

**Building and flashing the included firmware** (source in [`firmware/`](../../firmware/)):

- **Keil MDK** — open `firmware/Template/Keil5_project/Project.uvprojx` (target `GD32F303_FOC`; needs ARM Compiler 6 and the GigaDevice GD32F30x DFP), build, then download with your debugger.
- **GCC** — run `firmware/Template/GCC_project/build.bat` (arm-none-eabi-gcc and GNU make); `build.bat flash` programs `build\Project.hex` with a J-Link. Details: [firmware/Template/GCC_project/README.md](../../firmware/Template/GCC_project/README.md) (中文).

The firmware is a single image that starts at `0x08000000` — there is no bootloader. Before the first start, open `firmware/Template/foc/foc_config.h` and enter the parameters of your motor (pole pairs, phase resistance, inductance, flux linkage); the defaults are the values of the author's reference motor (3505).

## 5. Setting the over-current threshold

The over-current comparator monitors the sum of the three low-side currents. The threshold is set with `VR1`:

`I_trip = (V_AOCS − 1.65 V) / 0.02848`

For example, a trimmer voltage of 1.94 V corresponds to a trip level of about 10 A. `AOCS` is also routed to PA3 of the MCU, so the firmware can read the configured threshold. Start with plenty of margin and tighten it once the current loop is tuned.

## 6. Connecting the motor and viewing waveforms

1. Connect the motor phases to `MA`, `MB`, `MC`. The phase order is not a safety concern — if the direction of rotation is wrong, swap any two phases or invert it in the firmware.
2. Connect the USB-TTL adapter to `H2`: adapter **RX ← PB6 (USART0_TX, pin 7)**, adapter **TX → PB7 (USART0_RX, pin 5)**, GND to pin 3. **3.3 V levels only.**
3. Open the serial port in a JustFloat-compatible host such as VOFA+ (4 000 000 baud, 8N1). The firmware streams four channels: `ia`, `ib`, `ic` and `observer.theta`.
4. The speed is set with the on-board potentiometer `R7`: below 0.4 V the motor is stopped (a latched fault is cleared as well), from 0.5 V it starts, and 0.5 – 2.5 V maps linearly to the speed range. The user LED blinks at 1 Hz when everything is normal and at 5 Hz when a fault is latched.
5. To run a different motor, follow the commissioning guide in [firmware.md](firmware.md#6-commissioning-a-new-motor).

## 7. Connecting a KTH5502 encoder (sensored FOC, in development)

Wire the encoder to the GPIO header `H2`:

| Encoder signal | H2 pin | MCU pin |
| --- | --- | --- |
| VCC (3.3 V) | 1 or 18 | — |
| GND | 3 or 20 | — |
| NSS / CS | 15 | PA15 (SPI0_NSS) |
| SCK / SCL | 13 | PB3 (SPI0_SCK) |
| MISO / SDA | 11 | PB4 (SPI0_MISO) |
| MOSI | 9 | PB5 (SPI0_MOSI) |

For the I²C interface use SCL on pin 16 (PB8) and SDA on pin 14 (PB9). The encoder must be powered from 3.3 V, the same level as the MCU. The released firmware does not use the encoder yet — this wiring is prepared for the sensored FOC firmware that is in development.

## 8. Looking at current waveforms with an oscilloscope

Connect the probe to the `IA`, `IB` or `IBUS` test point and the probe's ground spring to the GND hole right next to it. A short ground spring instead of a long crocodile clip noticeably reduces switching noise and lead inductance, giving clean current waveforms. The six PWM signals on `H1` can be observed with a logic analyzer to check the waveforms and the dead time.

## 9. Precautions

- The maximum output current is 5 A. Monitor the board temperature during continuous high-current operation and add heat sinking if necessary.
- When you modify the open-source firmware, **always keep the mechanism that switches off the PWM immediately in the over-current interrupt**, and give this interrupt the highest priority.
- All header signals are 3.3 V — never apply voltages above the MCU's rating. Do not draw more than 30 mA in total from the header's 3.3 V pins, otherwise the op-amp bias voltage loses accuracy.
- When using the GPIO header for your own peripherals, watch out for conflicts with the on-board functions (UART, PWM, ADC, and so on).
- The power stage generates heat. Motor stalls and fast acceleration or deceleration increase the current considerably.
