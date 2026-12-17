# Firmware guide — sensored FOC on the GD32F303

[← Back to README](../../README.md) | [中文版](../zh/firmware.md)

This guide describes the sensored FOC firmware in [`firmware/`](../../firmware/) on the branch `main-sensored-foc`: what it does, how to build and flash it, how to wire it up, and how to get a new motor running. The hardware background is in the [hardware description](hardware.md); the first steps with the board are in [getting started](getting-started.md).

The sensorless FOC firmware (tag `V0.1`, sliding-mode observer + I/F start-up) is on the `main` branch and has its own firmware guide.

## Contents

1. [Overview](#1-overview)
2. [Software structure](#2-software-structure)
3. [Building and flashing](#3-building-and-flashing)
4. [Wiring and power-up self-check](#4-wiring-and-power-up-self-check)
5. [Commissioning a new motor](#5-commissioning-a-new-motor)
6. [Request mailbox: controlling the motor from a debugger](#6-request-mailbox-controlling-the-motor-from-a-debugger)
7. [Waveform output](#7-waveform-output)
8. [Fault codes](#8-fault-codes)
9. [Parameters at a glance](#9-parameters-at-a-glance)

## 1. Overview

The firmware runs sensored FOC on the board's GD32F303 (120 MHz, 20 kHz centre-aligned PWM); the rotor position comes from a KTH5502 magnetic encoder:

- **Position feedback** — a KTH5502 (3D Hall, 16-bit absolute mechanical angle) on SPI0, using only three signal lines: NSS `PA15`, SCK `PB3`, DATA `PB4` (the chip's SDI and SDO share one line). The current-loop interrupt reads one angle frame per PWM period, about 11 µs (19 µs worst case measured), in parallel with the ADC conversion.
- **Electrical angle** — `θe = wrap(dir × P × θm + offset)`. The pole pairs `P`, the count direction `dir` and the zero offset come from the **encoder calibration** (or are entered directly in `foc_config.h`).
- **Speed** — a second-order PLL tracks the electrical angle and also provides the multi-turn mechanical position.
- **Start-up** — the rotor position is always known, so there is no alignment or open-loop drag: the motor goes straight into closed loop from standstill, and the minimum speed is limited only by the encoder resolution.
- **Closed loop** — d/q current loops (20 kHz) → speed PI (1 ms) → position loop (1 ms, position mode only). The position is in mechanical revolutions and is multi-turn.
- **Command sources** — the on-board speed potentiometer (enabled by default), application code calling the C API, or a debugger writing to the request mailbox `g_app_request`.
- **Encoder calibration** — a small current drags the rotor through one full turn and measures the zero offset, the direction and the pole pairs automatically; about 6 s.
- **Protection** — software over-current, bus over-voltage / under-voltage, encoder loss, position following error, over-temperature; the hardware comparator acts through the `TIMER0` break input; an independent watchdog.
- **Scope output** — four channels streamed as JustFloat frames over UART at 4 Mbps.

The controller is a state machine that runs in the 1 ms task:

| State | Name | What happens |
| --- | --- | --- |
| 0 | `IDLE` | PWM outputs off |
| 4 | `RUN` | Closed-loop run. `control_mode` 0 is speed mode, 1 is position mode |
| 6 | `FAULT` | Fault latched, PWM outputs off |
| 7 | `ENC_CALIB` | Encoder calibration, the rotor is dragged with a small current |

Before the motor is started from `IDLE` the controller checks two things: the encoder is calibrated (or the compile-time calibration is filled in), and it delivers valid readings. If either fails the start is refused and the reason is in `g_motor_ctrl.start_refused` (see [section 8](#8-fault-codes)).

The fast loop runs in the TIMER0 update interrupt at 20 kHz: read the encoder → wait for the ADC → phase currents and bus voltage → encoder tracking (electrical angle, speed, position) → Park transform → current loops → inverse Park transform → SVPWM. The main loop runs the 1 ms task (speed loop, position loop, state machine), UART transmit, the 100 ms task (potentiometer, temperature supervision, fault LED) and the 1 s heartbeat, and feeds the independent watchdog.

## 2. Software structure

```text
firmware/
├── Template/
│   ├── main.c, gd32f30x_it.c, systick.c   ← application entry, interrupt handlers, time base
│   ├── app/                 ← application layer: app, app_dev (UART DMA queues, scope frames, break handler),
│   │                           app_request (request mailbox), speed_pot, systime
│   ├── foc/                 ← control layer: motor_ctrl (state machine, cascaded loops), foc_enc (encoder tracking),
│   │                           foc_enc_calib (encoder calibration), foc_pi, foc_svpwm, foc_transform, foc_math,
│   │                           foc_config.h (all motor and algorithm parameters)
│   ├── src/board/           ← board layer: ZF_EVB_L24V1 (pins, PWM, ADC, UART, encoder SPI0 pins), adcMeas, NTC table
│   ├── src/encoder/         ← KTH5502 driver: kth5502.c (protocol and state machine), kth5502_bus.c (3-wire SPI frames)
│   ├── Keil5_project/       ← Keil MDK project (ARM Compiler 6) and J-Link user tools
│   └── GCC_project/         ← Makefile, linker script, startup file, build.bat / download.bat
└── Firmware/                ← driver layer: GD32F30x standard peripheral library and CMSIS
```

All parameters of the algorithm are in one header, `foc/foc_config.h`, in six sections: motor, loops, encoder, encoder calibration, protection, potentiometer. Everything that depends on the board — pin assignments, shunt and divider values, temperature limits — is in `src/board/ZF_EVB_L24V1.h`, so the control code can be reused on another board by replacing the board layer.

## 3. Building and flashing

Two projects build the same sources:

| Project | Path | Toolchain |
| --- | --- | --- |
| Keil MDK | `firmware/Template/Keil5_project/Project.uvprojx` (target `GD32F303_FOC`) | ARM Compiler 6, GigaDevice GD32F30x DFP |
| GCC | `firmware/Template/GCC_project/` (`build.bat` or `mingw32-make`) | arm-none-eabi-gcc, GNU make 4.0 or later |

- **Keil** — open the project, build, then download with your debugger. The project is set up for J-Link; select your own probe in the debug settings.
- **GCC** — `build.bat` builds `build\Project.hex`, `.bin` and `.elf`; `build.bat flash` programs the hex with a J-Link. The GCC guide (中文) is [GCC_project/README.md](../../firmware/Template/GCC_project/README.md).

The firmware is a single image that starts at `0x08000000` (256 KB Flash, 48 KB RAM); there is no bootloader, and `BOOT0` is tied to ground on the board. Image size: about 19 KB of Flash and 4 KB of RAM with GCC, about 21 KB of Flash and 3.5 KB of RAM with Keil.

Both projects select the device `GD32F303RC`. The board uses the `GD32F303CCT6`, which has the same Flash and RAM, so the firmware runs on it unchanged.

Two compile switches are in `app/app_setup.h`: `APP_SPEED_POT_ENABLE` (1 by default; set it to 0 to leave the motor to the API alone) and `APP_SCOPE_LOG_ENABLE` (1 by default, UART scope output).

## 4. Wiring and power-up self-check

### Encoder wiring

The KTH5502 connects to the GPIO header `H2` with only three signal lines:

| Encoder signal | `H2` pin | MCU pin | Notes |
| --- | --- | --- | --- |
| VCC (3.3 V) | 1 or 18 | — | Must be 3.3 V, the same level as the MCU |
| GND | 3 or 20 | — | |
| SENB / CS (chip select) | 15 | PA15 | `SPI0_NSS`, software controlled |
| SCK (clock) | 13 | PB3 | `SPI0_SCK`, 3.75 MHz |
| DATA | 11 | PB4 | `SPI0_MISO`, bidirectional: the command comes from the MCU, the data from the chip |

- This is 3-wire SPI: the chip's SDI and SDO share one line internally, so MOSI is not needed.
- The chip's MODE pin can be left open (internal pull-up, SPI / I²C mode by default).
- `PA15`, `PB3` and `PB4` are JTAG pins after reset. The firmware disables JTAG and keeps SWD only, which frees these three pins for the encoder — so **the debugger must use SWD**.
- The zero offset changes when the chip or the magnet is moved; calibrate again afterwards.

### Power-up self-check

1. Power the board with the potentiometer turned down (below 0.4 V). The user LED blinks at 1 Hz when the controller is fault-free and at 5 Hz when a fault is latched.
2. Verify in the debugger's Watch window:
   - `g_kth5502.flags`: bit 0 (READY), bit 1 (CM, continuous measurement mode) and bit 2 (CRC checking on) should all be 1. Bit 5 (NO_RESP) set means the chip does not answer: check the wiring and the supply.
   - `g_kth5502.total_err` should be 0 or not growing, and `g_kth5502.spi_timeouts` should be 0.
   - `g_motor_ctrl.vbus` matches your multimeter.
   - Turn the motor by hand: `g_kth5502.raw` (0 – 65535 per turn) changes smoothly.
   - `g_motor_ctrl.encoder.calibrated` is 1: the firmware uses the compile-time calibration in section 3 of `foc_config.h`.

## 5. Commissioning a new motor

All parameters live in `firmware/Template/foc/foc_config.h`; the numbered sections below refer to the sections of that file. Follow the five steps below for a new motor. The encoder calibration and the speed and position commands can be given from a debugger through the [request mailbox](#6-request-mailbox-controlling-the-motor-from-a-debugger), without changing the firmware.

### Step 1: Protection limits and conservative currents

1. **Protection limits** (section 5): set `PROTECT_OVERVOLTAGE_V`, `PROTECT_UNDERVOLTAGE_V` and `PROTECT_OVERCURRENT_TRIP_A` to match your supply and motor. QFOCEVB_LV24 is rated for 5 A — check these values against it.
2. **Current limit** (section 2): `SPEED_LOOP_OUTPUT_LIMIT_A` is the q-axis current limit; start at about 20 % – 30 % of the motor's rated current.
3. **Drag current**: the encoder calibration uses `ENC_CALIB_CURRENT_A` (section 4). Start small; the rotor must follow smoothly.
4. Keep the bench supply current-limited at first.

### Step 2: Encoder calibration (zero offset, direction, pole pairs)

The calibration drags the rotor through one full turn with the current vector and records "commanded electrical angle ~ encoder reading" while it turns. A least-squares fit of that straight line gives the slope `dir × P` and, from the intercept, the zero offset. The zero is approached from both directions and averaged, so the resting-point error from friction and cogging cancels.

- The rotor must be **free to turn a full revolution**, and the encoder must read correctly.
- Start: `motor_ctrl_encoder_calibrate_start()`, or mailbox `op = 3`. About 6 s for a 4-pole-pair motor.
- `g_motor_ctrl.state` is 7 meanwhile, and 0 again afterwards. Turning the potentiometer or sending a speed command during the calibration aborts it.
- The results are in `g_motor_ctrl.enc_calib`: `pole_pairs`, `direction` (+1 / −1), `offset_rad`; `state` 20 means done, 21 means failed (see `fault`).
- The results live in RAM only and take effect **immediately**. To keep them for the next power-up, enter the three values in section 3 of `foc_config.h`:

```c
#define ENCODER_DIRECTION      (+1)
#define ENCODER_OFFSET_RAD     (3.71f)
```

and the pole pairs in `MOTOR_POLE_PAIRS` in section 1.

Drag speed, acceleration, thresholds and the timeout are in section 4. If the current is too small and the rotor does not move, raise `ENC_CALIB_CURRENT_A`; for a motor with a large inertia or friction lower `ENC_CALIB_ELEC_SPEED_RAD_PER_S`.

### Step 3: Motor parameters (Rs, Ld, Lq)

The current loops are tuned from the motor model (`Kp = L·ωc`, `Ki = R·ωc`), so the three values in section 1 of `foc_config.h` must match your motor. They are compile-time constants: enter them, rebuild and flash.

- `MOTOR_RESISTANCE_OHM`: phase resistance. Take it from the motor datasheet, or measure the resistance between two motor leads with the motor disconnected — the phase resistance is half of it (equivalent star connection).
- `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H`: d-axis / q-axis inductance. From the datasheet, or measured between two motor leads with an LCR meter at 1 kHz: for a surface-PM motor `Ld` ≈ `Lq` ≈ half the reading; for an interior-PM motor the reading varies between 2 `Ld` and 2 `Lq` as the rotor turns.
- The values only have to be roughly right. If the current loop whines or oscillates, the inductance entered is too high or the resistance too low: correct them, or lower `CURRENT_LOOP_BANDWIDTH_HZ` (section 2).

### Step 4: Speed control

Once the zero offset and the pole pairs are known the motor runs closed loop. Command a medium speed (600 rpm, for example) in both directions:

- At constant speed `g_motor_ctrl.speed_rpm` should be close to the command, and `g_motor_ctrl.id_avg` (the d-axis current averaged over 256 ms) should be close to 0 — if it is not, the electrical zero offset is off.
- **Current loop**: if you hear a high-pitched whine or see current ripple, lower `CURRENT_LOOP_BANDWIDTH_HZ` (default `1000 Hz`).
- **Speed loop**: raise `SPEED_LOOP_KP_A_PER_RPM` until the step response overshoots or oscillates, then halve it; then tune `SPEED_LOOP_KI_A_PER_RPM_S` (`Kp / Ki` around `0.05 – 0.2 s`).
- **Dynamics**: adjust `SPEED_ACCELERATION_RPM_PER_S` and `SPEED_DECELERATION_RPM_PER_S` to the inertia of the load.

### Step 5: Position control

`motor_ctrl_set_position()` takes a multi-turn mechanical position in revolutions. The position at power-up is 0, and `motor_ctrl_set_position_zero()` defines the current position as zero.

The position command first passes through a trapezoidal profile (speed and acceleration limits, decelerating exactly onto the target). The position P controller then turns the profile into a speed command that goes straight to the speed loop, without a speed ramp.

- A larger `POSITION_LOOP_KP_PER_S` reaches the target faster; too large overshoots or oscillates.
- `POSITION_LOOP_SPEED_LIMIT_RPM` and `POSITION_LOOP_ACCEL_RPM_PER_S` are the profile's maximum speed and acceleration.
- A following error above `POSITION_LOOP_FOLLOWING_ERROR_REV` for longer than `POSITION_LOOP_FOLLOWING_ERROR_MS` trips fault `0x10`: lower the profile speed or acceleration, or widen the limit.

**Rotor inertia**: the firmware uses it only in the acceleration feed-forward of the position loop. Before setting `POSITION_LOOP_ACCEL_FF_ENABLE` to 1, enter the inertia `J` (rotor plus load, kg·m²) in `MOTOR_ROTOR_INERTIA_KG_M2`. When it is unknown, leave the feed-forward off; nothing else in the firmware depends on it.

To measure it: accelerate the unloaded motor in closed loop and note the q-axis current `iq` and the mechanical angular acceleration `α`; `J = Kt × iq / α` with `Kt = 1.5 × P × ψf` (`ψf` is `MOTOR_FLUX_LINKAGE_WB`). Typical values: gimbal motors around `1e-6 – 1e-5`, 57-frame servo motors around `1e-4 – 1e-3`.

## 6. Request mailbox: controlling the motor from a debugger

Without changing the firmware, three 32-bit words written from a debugger memory window (Keil's Memory / Watch window, J-Scope or the J-Link command line) control the motor:

```c
g_app_request.arg0 = 5.0f;   /* 1. the argument (commands without one skip this) */
g_app_request.op   = 5;      /* 2. request number */
/* 3. wait for op to return to 0, then read result */
```

| `op` | Action | `arg0` | `result` |
| --- | --- | --- | --- |
| 1 | Clear latched faults | — | 1 = there was a fault before |
| 3 | Start the encoder calibration | — | 1 = started |
| 4 | Speed command | target speed [rpm], 0 = stop | the target actually in effect |
| 5 | Position command | target position [rev] | 0 = start refused |
| 6 | Define the current position as zero | — | 0 |
| 8 | Read the status | — | fault bitmask in the upper 8 bits, state in the lower 8 |
| 9 | Read the position | — | `arg0` becomes the measured position [rev] |

- A `result` of −1 means the request number is unknown.
- The calibration results are not returned through the mailbox; they are in `g_motor_ctrl.enc_calib`.
- `arg0` is a 32-bit float and must be written in IEEE 754 single precision (5.0 is `0x40A00000`, for example).
- **Interaction with the potentiometer**: when the potentiometer is not at zero, a speed or position request takes over and the potentiometer stops commanding the motor until it is turned back to zero. At zero the potentiometer sends no command at all, and the motor is entirely under API control.

## 7. Waveform output

`USART0` sends one JustFloat frame per current-loop cycle — four 32-bit floats followed by the tail word `0x7F800000` — on PB6 (TX) and PB7 (RX) at 4 000 000 baud, 8N1. When the transmit queue is full, whole frames are dropped, so the stream stays in sync. The channels are the arguments of `app_dev_scope_log_isr()` in `app_execute_adc_isr()` (`firmware/Template/app/app.c`): `I0 = ia`, `I1 = ib`, `I2 = ic`, `I3 = theta_e_rad` (the electrical angle used for the Park transform).

1. Connect a 3.3 V USB-TTL adapter: adapter RX ← PB6 (H2 pin 7), adapter TX → PB7 (H2 pin 5), GND → pin 3.
2. In VOFA+ select the protocol **JustFloat**, the serial port, and 4000000 baud.

## 8. Fault codes

`g_motor_ctrl.fault` is a bit mask. A latched fault makes the user LED blink at 5 Hz. Turning the potentiometer below 0.4 V, calling `motor_ctrl_clear_fault()` or mailbox `op = 1` clears it.

| Code | Meaning | Typical action |
| --- | --- | --- |
| `0x01` | Over-current / hardware break | Check the phase order and the current-loop bandwidth, check `PROTECT_OVERCURRENT_TRIP_A` and the trimmer `VR1` |
| `0x02` / `0x04` | Bus over-voltage / under-voltage | Check the supply, or reduce the deceleration (regeneration raises the bus voltage) |
| `0x08` | Encoder lost | No valid reading for 5 ms after the first valid one (latched at standstill as well). Check the wiring, the 3.3 V supply and the MODE pin; see `g_kth5502.flags` and `g_kth5502.total_err` |
| `0x10` | Position following error | Lower the profile speed or acceleration, check the q-axis current limit `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | Over-temperature | Check the cooling; see `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

**Start refused** (the motor does not move and no fault is latched): read `g_motor_ctrl.start_refused`.

| Value | Meaning | Action |
| --- | --- | --- |
| 0 | Not refused | |
| 1 | Encoder not calibrated | Run the encoder calibration, or enter the calibration in section 3 of `foc_config.h` and set `ENCODER_USE_COMPILE_TIME_CALIB` to 1 |
| 2 | No valid encoder reading | The chip is not configured yet (a few tens of ms after power-up), the wiring is wrong or the chip is faulty; see `g_kth5502.flags` |

**Encoder calibration failed** (`g_motor_ctrl.enc_calib.state` is 21, see `fault`):

| Value | Meaning | Action |
| --- | --- | --- |
| 1 | The rotor did not move | Raise `ENC_CALIB_CURRENT_A`; make sure the encoder reads |
| 2 | Many electrical revolutions without one mechanical turn | The load is blocked, or the pole pairs exceed `ENC_CALIB_MAX_POLE_PAIRS` |
| 3 | Fit results disagree | The rotor lost step (lower the drag speed and acceleration) or the mechanics have too much backlash |
| 4 | Timeout | See `ENC_CALIB_TIMEOUT_MS` |
| 5 | Aborted | A fault or a motion command arrived during the calibration |

## 9. Parameters at a glance

Defaults of `foc/foc_config.h` as shipped — they were measured on the **commissioning motor of the sensored firmware** and are not universal values. That motor is a 4-pole-pair PMSM with `Rs` ≈ 1.0 Ω and `Ld` / `Lq` ≈ 1.5 mH.

Using the 3505 reference motor of the sensorless firmware (9 pole pairs, 0.083 Ω, 30 µH) with this firmware requires the encoder calibration and its motor parameters first; this combination has not been verified on the board yet.

| Group | Parameter | Default | Meaning |
| --- | --- | --- | --- |
| Motor | `MOTOR_POLE_PAIRS` | 4 | Pole pairs (from the encoder calibration) |
| | `SPEED_MAX_RPM` | 3000 rpm | Maximum mechanical speed |
| | `MOTOR_RESISTANCE_OHM` | 1.0 Ω | Phase resistance |
| | `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 1.46 mH / 1.44 mH | d-axis / q-axis inductance |
| | `MOTOR_FLUX_LINKAGE_WB` | 6.5 × 10⁻³ Wb | PM flux linkage |
| | `MOTOR_ROTOR_INERTIA_KG_M2` | 0 | Rotor inertia, to be filled in by the user; 0 = no acceleration feed-forward |
| Loops | `CURRENT_LOOP_BANDWIDTH_HZ` | 1000 Hz | Current-loop bandwidth (`Kp = L × ωc`, `Ki = R × ωc`) |
| | `SPEED_LOOP_KP_A_PER_RPM` / `SPEED_LOOP_KI_A_PER_RPM_S` | 0.0006 / 0.012 | Speed-loop gains |
| | `SPEED_LOOP_OUTPUT_LIMIT_A` | 2 A | q-axis current limit |
| | `SPEED_ACCELERATION_RPM_PER_S` / `SPEED_DECELERATION_RPM_PER_S` | 2000 / 2000 rpm/s | Speed ramps |
| | `SPEED_STOP_RPM` / `SPEED_MIN_RPM` | 5 rpm / 1 rpm | Standstill threshold / smallest non-zero command |
| | `POSITION_LOOP_KP_PER_S` | 20 /s | Position-loop gain |
| | `POSITION_LOOP_SPEED_LIMIT_RPM` | 1000 rpm | Maximum speed of the position profile |
| | `POSITION_LOOP_ACCEL_RPM_PER_S` | 2000 rpm/s | Acceleration of the position profile |
| | `POSITION_LOOP_FOLLOWING_ERROR_REV` / `_MS` | 1.0 rev / 200 ms | Following-error limit and confirm time |
| | `POSITION_TARGET_LIMIT_REV` | 1000 rev | Position command clamp |
| Encoder | `ENCODER_PLL_DAMPING_RATIO` / `ENCODER_PLL_NATURAL_FREQ_RAD_PER_S` | 1.0 / 300 rad/s | Damping and natural frequency of the speed PLL |
| | `ENCODER_FAULT_TICKS` | 100 | Consecutive invalid ticks before an encoder fault (5 ms) |
| | `ENCODER_USE_COMPILE_TIME_CALIB` | 1 | 1 = use the three values below at power-up |
| | `ENCODER_DIRECTION` / `ENCODER_OFFSET_RAD` | +1 / 3.71 rad | Count direction and electrical zero (measured on the commissioning motor) |
| Encoder calibration | `ENC_CALIB_CURRENT_A` / `ENC_CALIB_ALIGN_MS` | 1.0 A / 300 ms | Drag current and alignment hold time |
| | `ENC_CALIB_ELEC_SPEED_RAD_PER_S` | 2 electrical rev/s | Drag electrical speed |
| | `ENC_CALIB_ELEC_ACCEL_RAD_PER_S2` | 10 electrical rev/s² | Drag electrical acceleration |
| Protection | `PROTECT_OVERCURRENT_TRIP_A` | 20 A | Software over-current threshold |
| | `PROTECT_OVERVOLTAGE_V` / `PROTECT_UNDERVOLTAGE_V` | 26 V / 10 V | Bus voltage limits |
| Potentiometer | `SPEED_POT_OFF_VOLTAGE_V` / `SPEED_POT_HYSTERESIS_V` | 0.4 V / 0.1 V | Stop (and clear-fault) threshold and hysteresis |
| | `SPEED_POT_MIN_VOLTAGE_V` / `SPEED_POT_MAX_VOLTAGE_V` | 0.5 V / 2.5 V | Linear speed range |
| | `SPEED_POT_MIN_RPM` | 30 rpm | Lowest potentiometer speed |

Between 0.5 V and 2.5 V the potentiometer maps linearly from `SPEED_POT_MIN_RPM` to `SPEED_MAX_RPM`. The temperature limits (`BOARD_INVERTER_OVERTEMPERATURE_C` 120 °C, `BOARD_MCU_OVERTEMPERATURE_C` 80 °C) and the sensing coefficients are in `src/board/ZF_EVB_L24V1.h`.
