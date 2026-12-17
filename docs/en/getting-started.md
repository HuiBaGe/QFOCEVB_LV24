# Getting started with QFOCEVB_LV24

[← Back to README](../../README.md) | [中文版](../zh/getting-started.md)

## 1. What you need

| Item | Description |
| --- | --- |
| QFOCEVB_LV24 board | Hardware V1.0 |
| DC power supply | 7 – 24 V (2S – 5S LiPo or a 12 V adapter); a current-limited lab supply is recommended |
| Motor | Three-phase PMSM / BLDC, typically a 42-series (NEMA 17 frame) 24 V / 30 W motor; the defaults of this branch's firmware match a 4-pole-pair motor (1 Ω, 1.5 mH) — for other motors the firmware calibrates the encoder itself, and the motor parameters are entered in `foc_config.h` |
| SWD debugger | J-Link or compatible, 4-wire SWD |
| USB-TTL adapter | 3.3 V levels, for the UART waveform stream (4 000 000 baud) |
| Host software | Any JustFloat-compatible serial plotter, for example VOFA+ — live waveforms |
| Magnetic encoder | KTH5502 (16-bit, 3-wire SPI) — the firmware of this branch is sensored FOC and needs it |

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

The firmware is a single image that starts at `0x08000000` — there is no bootloader. The firmware of this branch is sensored FOC, so connect the encoder first (section 7). The defaults in `firmware/Template/foc/foc_config.h` match a 4-pole-pair motor (1 Ω, 1.5 mH); for another motor follow the commissioning guide in the [firmware guide](firmware.md#5-commissioning-a-new-motor) : the firmware measures the encoder calibration itself, and the motor parameters are entered in `foc_config.h`.

## 5. Setting the over-current threshold

The over-current comparator monitors the sum of the three low-side currents. The threshold is set with `VR1`:

`I_trip = (V_AOCS − 1.65 V) / 0.02848`

For example, a trimmer voltage of 1.94 V corresponds to a trip level of about 10 A. `AOCS` is also routed to PA3 of the MCU, so the firmware can read the configured threshold. Start with plenty of margin and tighten it once the current loop is tuned.

## 6. Connecting the motor and viewing waveforms

1. Connect the motor phases to `MA`, `MB`, `MC`. The phase order is not a safety concern — if the direction of rotation is wrong, swap any two phases or invert it in the firmware.
2. Connect the USB-TTL adapter to `H2`: adapter **RX ← PB6 (USART0_TX, pin 7)**, adapter **TX → PB7 (USART0_RX, pin 5)**, GND to pin 3. **3.3 V levels only.**
3. Open the serial port in a JustFloat-compatible host such as VOFA+ (4 000 000 baud, 8N1). The firmware streams four channels: `ia`, `ib`, `ic` and `theta_e_rad` (the electrical angle used for the Park transform).
4. The speed is set with the on-board potentiometer `R7`: below 0.4 V the motor is stopped (a latched fault is cleared as well), from 0.5 V it starts, and 0.5 – 2.5 V maps linearly to the speed range. The user LED blinks at 1 Hz when everything is normal and at 5 Hz when a fault is latched.
5. If the motor does not start and no fault is latched, `g_motor_ctrl.start_refused` gives the reason (1 = encoder not calibrated, 2 = no valid encoder reading).
6. To run a different motor, follow the commissioning guide in [firmware.md](firmware.md#5-commissioning-a-new-motor).

## 7. Connecting the KTH5502 encoder

The sensored FOC firmware of this branch needs the encoder. Wire it to the GPIO header `H2` with three signal lines:

| Encoder signal | H2 pin | MCU pin |
| --- | --- | --- |
| VCC (3.3 V) | 1 or 18 | — |
| GND | 3 or 20 | — |
| SENB / CS | 15 | PA15 (SPI0_NSS) |
| SCK | 13 | PB3 (SPI0_SCK) |
| DATA | 11 | PB4 (SPI0_MISO) |

- 3-wire SPI: the chip's SDI and SDO share one line, so there is no MOSI. The MODE pin can be left open (internal pull-up, SPI / I²C mode by default).
- The encoder must be powered from 3.3 V, the same level as the MCU.
- `PA15`, `PB3` and `PB4` are JTAG pins after reset; the firmware disables JTAG, so the debugger must use **SWD only**.
- After wiring a different motor or moving the magnet, run the encoder calibration and enter the motor parameters — see the [firmware guide](firmware.md#5-commissioning-a-new-motor).

## 8. Looking at current waveforms with an oscilloscope

Connect the probe to the `IA`, `IB` or `IBUS` test point and the probe's ground spring to the GND hole right next to it. A short ground spring instead of a long crocodile clip noticeably reduces switching noise and lead inductance, giving clean current waveforms. The six PWM signals on `H1` can be observed with a logic analyzer to check the waveforms and the dead time.

## 9. Precautions

- The maximum output current is 5 A. Monitor the board temperature during continuous high-current operation and add heat sinking if necessary.
- When you modify the open-source firmware, **always keep the mechanism that switches off the PWM immediately in the over-current interrupt**, and give this interrupt the highest priority.
- All header signals are 3.3 V — never apply voltages above the MCU's rating. Do not draw more than 30 mA in total from the header's 3.3 V pins, otherwise the op-amp bias voltage loses accuracy.
- When using the GPIO header for your own peripherals, watch out for conflicts with the on-board functions (UART, PWM, ADC, and so on).
- The power stage generates heat. Motor stalls and fast acceleration or deceleration increase the current considerably.
