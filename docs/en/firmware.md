# Firmware guide — sensorless FOC on the GD32F303

[← Back to README](../../README.md) | [中文版](../zh/firmware.md)

This guide describes the firmware in [`firmware/`](../../firmware/) (tag `V0.1`): what it does, how to build and flash it, how to run a motor, and how to commission it for a new motor. The hardware background is in the [hardware description](hardware.md); the first steps with the board are in [getting started](getting-started.md).

## Contents

1. [Overview](#1-overview)
2. [Software structure](#2-software-structure)
3. [Building and flashing](#3-building-and-flashing)
4. [Running the motor](#4-running-the-motor)
5. [Waveform output](#5-waveform-output)
6. [Commissioning a new motor](#6-commissioning-a-new-motor)
7. [Fault codes](#7-fault-codes)
8. [Parameters at a glance](#8-parameters-at-a-glance)

## 1. Overview

The firmware runs sensorless FOC on the board's GD32F303 (120 MHz, 20 kHz centre-aligned PWM):

- **Position estimation** — a sliding-mode observer (SMO) with a normalised PLL estimates the rotor's electrical angle and speed from the phase currents and from the voltages applied by the inverter.
- **Start-up** — the motor is started in I/F open-loop mode: the rotor is aligned, then driven by a current vector whose frequency ramps up. A **dual-DQ projection** hands the current over to the observer's coordinate frame.
- **Closed loop** — d/q current control with `id = 0` and a speed loop.
- **Speed command** — the on-board potentiometer.
- **Scope output** — four channels streamed as JustFloat frames over UART at 4 Mbps.

The controller is a state machine that runs in the 1 ms task:

| State | Name | What happens |
| --- | --- | --- |
| 0 | `IDLE` | PWM outputs off |
| 1 | `ALIGN` | The rotor is pulled to a fixed angle with `IF_ALIGN_CURRENT_A`, held for `IF_ALIGN_HOLD_MS` |
| 2 | `RAMP` | Open-loop I/F ramp. At the switch speed the controller waits for the observer to converge (`IF_CONVERGE_*`), then projects the current into the observer's d/q frame and ramps the projected d-axis current down to zero (`IF_SWITCH_ID_RAMP_MS`) |
| 4 | `RUN` | Closed-loop speed control |
| 5 | `DECELERATION` | Controlled deceleration to standstill, then back to `IDLE` |
| 6 | `FAULT` | Fault latched, PWM outputs off; cleared through the potentiometer |

The fast loop runs in the TIMER0 update interrupt at 20 kHz: ADC raw values → phase currents and bus voltage → current loops and observer → SVPWM. The main loop runs the 1 ms task (speed loop, state machine, UART transmit), the 100 ms task (potentiometer, temperature supervision, fault LED) and the 1 s heartbeat, and feeds the independent watchdog.

## 2. Software structure

```text
firmware/
├── Template/
│   ├── main.c, gd32f30x_it.c, systick.c   ← application entry, interrupt handlers, time base
│   ├── app/                 ← application layer: app, app_dev (UART DMA queues, scope frames, break handler),
│   │                           speed_pot, systime
│   ├── foc/                 ← control layer: motor_ctrl (state machine, cascaded loops), foc_smo (SMO + PLL),
│   │                           foc_if (I/F start-up), foc_pi, foc_svpwm, foc_transform, foc_math and
│   │                           foc_config.h — all motor and algorithm parameters
│   ├── src/board/           ← board layer: ZF_EVB_L24V1 (pins, PWM, ADC, UART), adcMeas, NTC table
│   ├── src/encoder/         ← KTH5502 encoder driver — sensored FOC in development, not yet in the build
│   ├── Keil5_project/       ← Keil MDK project (ARM Compiler 6) and J-Link user tools
│   └── GCC_project/         ← Makefile, linker script, startup file, build.bat / download.bat
└── Firmware/                ← driver layer: GD32F30x standard peripheral library and CMSIS
```

All parameters of the algorithm are in one header, `foc/foc_config.h`. Everything that depends on the board — pin assignments, shunt and divider values, temperature limits — is in `src/board/ZF_EVB_L24V1.h`, so the control code can be reused on another board by replacing the board layer.

## 3. Building and flashing

Two projects build the same sources:

| Project | Path | Toolchain |
| --- | --- | --- |
| Keil MDK | `firmware/Template/Keil5_project/Project.uvprojx` (target `GD32F303_FOC`) | ARM Compiler 6, GigaDevice GD32F30x DFP |
| GCC | `firmware/Template/GCC_project/` (`build.bat` or `make`) | arm-none-eabi-gcc, GNU make 4.0 or later |

- **Keil** — open the project, build, then download with your debugger. The project is set up for J-Link; select your own probe in the debug settings.
- **GCC** — `build.bat` builds `build\Project.hex`, `.bin` and `.elf`; `build.bat flash` programs the hex with a J-Link. The GCC guide (中文) is [GCC_project/README.md](../../firmware/Template/GCC_project/README.md).

The firmware is a single image that starts at `0x08000000` (256 KB Flash, 48 KB RAM); there is no bootloader, and `BOOT0` is tied to ground on the board. The image is small — about 15 KB of Flash and 3.6 KB of RAM in the GCC build notes.

Both projects select the device `GD32F303RC`. The board uses the `GD32F303CCT6`, which has the same Flash and RAM, so the firmware runs on it unchanged.

## 4. Running the motor

1. **Before the first start**: the default parameters are the values of the author's reference motor (3505). Enter your motor's parameters (step 1 of the commissioning guide) and use a current-limited supply.
2. Power the board with the potentiometer turned down (below 0.4 V). The user LED blinks at 1 Hz when the controller is fault-free and at 5 Hz when a fault is latched.
3. Turn the potentiometer up. From 0.5 V the controller starts the motor; 0.5 – 2.5 V maps linearly from the minimum closed-loop speed (`IF_SWITCH_SPEED_RPM`, 2000 rpm by default) to `SPEED_MAX_RPM` (10 000 rpm by default).
4. Turn the potentiometer back below 0.4 V to stop the motor. This also clears a latched fault.

## 5. Waveform output

`USART0` sends one JustFloat frame per current-loop cycle — four 32-bit floats followed by the tail word `0x7F800000` — on PB6 (TX) and PB7 (RX) at 4 000 000 baud, 8N1. When the transmit queue is full, whole frames are dropped, so the stream stays in sync. The default channels are the arguments of `app_dev_scope_log_isr()` in `app_execute_adc_isr()` (`firmware/Template/app/app.c`): `I0 = ia`, `I1 = ib`, `I2 = ic`, `I3 = observer.theta`.

1. Connect a 3.3 V USB-TTL adapter: adapter RX ← PB6 (H2 pin 7), adapter TX → PB7 (H2 pin 5), GND → pin 3.
2. In VOFA+ select the protocol **JustFloat**, the serial port, and 4000000 baud.

Two captures made this way:

![Three-phase currents: alignment, I/F ramp, projection switch and closed-loop run](../images/waveform_phase_currents.png)

*Three-phase currents — rotor alignment, I/F ramp, projection switch, then closed-loop running.*

![Electrical angle estimated by the SMO observer](../images/waveform_smo_theta.png)

*Electrical angle estimated by the SMO (`observer.theta`), a sawtooth from 0 to 2π whose frequency follows the speed.*

## 6. Commissioning a new motor

All motor and algorithm parameters live in `firmware/Template/foc/foc_config.h`. The numbered sections below refer to the sections of that file.

### Step 1: Enter the motor and protection parameters

1. **Motor parameters** (section 1; the values of the reference 3505 motor are listed in section 8):
   - `MOTOR_POLE_PAIRS`: pole pairs `P`
   - `SPEED_MAX_RPM`: target maximum mechanical speed
   - `MOTOR_RESISTANCE_OHM`: phase resistance `Rs = R_LL / 2` (measure the line-to-line resistance and divide by 2)
   - `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H`: phase inductance `L = L_LL / 2` (set `Ld = Lq` for surface-mounted PM motors)
   - `MOTOR_FLUX_LINKAGE_WB`: PM flux linkage `psi_f ≈ 5.513 / (P × Kv)`, or spin the motor by hand, measure the line-to-line back-EMF peak-to-peak value `Vpp` and the electrical frequency `fe`, and compute `psi_f = Vpp / (2 × √3 × 2π × fe)`
2. **Protection limits** (section 5): set `PROTECT_OVERVOLTAGE_V`, `PROTECT_UNDERVOLTAGE_V` and `PROTECT_OVERCURRENT_TRIP_A` to match your supply and motor. QFOCEVB_LV24 is rated for 5 A — check these values and the speed loop's current limit `SPEED_LOOP_OUTPUT_LIMIT_A` against that.
3. **Conservative start-up current** (section 2): start with `IF_ALIGN_CURRENT_A` and `IF_START_CURRENT_A` at about 15 % – 25 % of the rated current.

### Step 2: Static power-up self-check

1. Turn the speed potentiometer all the way down (`< 0.4 V`) and power on with the DC bench supply current-limited to 2 – 3 A.
2. Check the LED: **1 Hz blink = normal**; **5 Hz fast blink = latched fault** (inspect `g_motor_ctrl.fault`).
3. Verify the static readings in the debugger's Watch window:
   - `g_motor_ctrl.vbus` matches your multimeter;
   - `g_motor_ctrl.ia / ib / ic` are all within `0 ± 0.2 A`;
   - turning the potentiometer changes `g_speed_pot.voltage_v` smoothly; return it below `0.4 V`.

### Step 3: Verify the rotor alignment and the current phase order

Turn the potentiometer above `0.5 V` to start, and watch the motor and the VOFA+ waveforms:

1. **Alignment (`state = 1`)**: the rotor snaps firmly to one angle without jitter; increase `IF_ALIGN_CURRENT_A` if it does not hold.
2. **Open-loop ramp (`state = 2`)**:
   - `ia / ib / ic` should be smooth, balanced sine waves;
   - `observer.theta` should be a clean, monotonic sawtooth;
   - `g_motor_ctrl.speed_rpm` and `g_motor_ctrl.if_ctrl.openloop_speed_rpm` must have the **same sign and close values**.
3. **If the sawtooth is noisy or the speed has the wrong sign**: stop immediately and verify the channel mapping and the sign of `ia / ib / ic` in `app/app.c`. A wrong phase order or polarity prevents the SMO from converging.

### Step 4: Tune the open-loop ramp and the projection switch (`RAMP → RUN`)

Adjust the parameters until the controller transitions cleanly into `g_motor_ctrl.state == 4 (RUN)`:

- **Shaking or a stall fault during the ramp (`fault = 0x08`)**: increase `IF_START_CURRENT_A` or reduce `IF_OPENLOOP_ACCELERATION_RPM_PER_S`.
- **Start-up failed, observer not converged (`fault = 0x10`)**:
  - increase `IF_OPENLOOP_MAX_SPEED_RPM` (currently linked to `IF_SWITCH_SPEED_RPM`) for a stronger back-EMF at the hand-over;
  - if the estimated speed lags or drifts, tune `SMO_SLIDING_GAIN_RATIO` (typically `1.5 – 2.5`) and `PLL_NATURAL_FREQ_RAD_PER_S` (typically `150 – 400`).
- **Torque dip or current spike at the hand-over**: check `g_motor_ctrl.if_ctrl.switch_id_a` and lengthen `IF_SWITCH_ID_RAMP_MS` (for example `200 – 400 ms`), so that the projected `Id` ramps smoothly down to zero.

### Step 5: Tune the closed loop and verify the full speed range

Once in `state == 4`, sweep the potentiometer across low, medium and high speeds:

1. **Current loop**: if you hear a high-pitched whine or see current ripple, lower `CURRENT_LOOP_BANDWIDTH_HZ` (default `1000 Hz`; try `500 – 800 Hz`).
2. **Speed loop**:
   - tune `SPEED_LOOP_KP_A_PER_RPM` first: raise it for a faster response, lower it if the speed overshoots or oscillates;
   - then tune `SPEED_LOOP_KI_A_PER_RPM_S`: raise it to remove the steady-state error faster, lower it if low-frequency hunting appears (keep `Kp / Ki` around `0.1 – 0.5 s`).
3. **Dynamics and current limit**: adjust `SPEED_ACCELERATION_RPM_PER_S`, `SPEED_DECELERATION_RPM_PER_S` and `SPEED_LOOP_OUTPUT_LIMIT_A` to the inertia of your load.
4. **Final check**: command a fast deceleration from high speed back to zero (verify a smooth `RUN(4) → DECELERATION(5) → IDLE(0)` stop), then raise the bench current limit for loaded testing.

## 7. Fault codes

`g_motor_ctrl.fault` is a bit mask. Return the potentiometer below 0.4 V to clear a latched fault.

| Code | Meaning | Typical action |
| --- | --- | --- |
| `0x01` | Over-current / hardware break | Check the phase order, lower the current-loop bandwidth or the start-up current, check `PROTECT_OVERCURRENT_TRIP_A` and the trimmer `VR1` |
| `0x02` / `0x04` | Bus over-voltage / under-voltage | Check the supply, or reduce the deceleration (regeneration raises the bus voltage) |
| `0x08` | Open-loop lost sync / stall | Increase `IF_START_CURRENT_A` or reduce `IF_OPENLOOP_ACCELERATION_RPM_PER_S` |
| `0x10` | Start-up failed (observer not converged) | Check `Rs`, `L`, `psi_f` and the phase order, raise the switch speed or tune the SMO / PLL |
| `0x20` | Closed-loop lost sync | Reduce the acceleration / deceleration, retune the speed loop, check `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | Over-temperature | Check the cooling; see `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

## 8. Parameters at a glance

Defaults of `foc/foc_config.h` as shipped — they are the author's values for their reference motor (3505) and bench supply, not universal settings.

Reference motor — the author's **3505** BLDC motor, on which firmware V0.1 was tuned. The default motor parameters match it, so the same motor is recommended as a companion to the board: after flashing, it runs without any parameter change — just turn the potentiometer:

![The author's 3505 reference motor](../images/motor-3505.png)

| Group | Parameter | Default | Meaning |
| --- | --- | --- | --- |
| Motor | `MOTOR_POLE_PAIRS` | 9 | Pole pairs |
| | `SPEED_MAX_RPM` | 10 000 rpm | Maximum mechanical speed |
| | `MOTOR_RESISTANCE_OHM` | 0.083 Ω | Phase resistance |
| | `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 30 µH / 33 µH | d-axis / q-axis inductance |
| | `MOTOR_FLUX_LINKAGE_WB` | 9.14 × 10⁻⁴ Wb | PM flux linkage |
| I/F start-up | `IF_ALIGN_CURRENT_A` / `IF_ALIGN_HOLD_MS` | 1.0 A / 1000 ms | Alignment current and hold time |
| | `IF_START_CURRENT_A` | 1.0 A | Open-loop current amplitude |
| | `IF_OPENLOOP_ACCELERATION_RPM_PER_S` | 1000 rpm/s | Open-loop acceleration |
| | `IF_OPENLOOP_START_SPEED_RPM` / `IF_OPENLOOP_MAX_SPEED_RPM` | 15 rpm / 2000 rpm | Open-loop speed range |
| | `IF_SWITCH_SPEED_RPM` | = `IF_OPENLOOP_MAX_SPEED_RPM` | Switch speed and minimum closed-loop speed |
| | `IF_SWITCH_ID_RAMP_MS` | 200 ms | Ramp time of the projected d-axis current |
| Loops | `CURRENT_LOOP_BANDWIDTH_HZ` | 1000 Hz | Current-loop bandwidth (`Kp = L × ωc`, `Ki = R × ωc`) |
| | `SPEED_LOOP_KP_A_PER_RPM` / `SPEED_LOOP_KI_A_PER_RPM_S` | 0.005 / 0.025 | Speed-loop gains |
| | `SPEED_LOOP_OUTPUT_LIMIT_A` | 30 A | q-axis current limit |
| | `SPEED_ACCELERATION_RPM_PER_S` / `SPEED_DECELERATION_RPM_PER_S` | 500 / 500 rpm/s | Speed ramps |
| Observer | `SMO_SLIDING_GAIN_RATIO` | 2.0 | Sliding gain relative to the maximum back-EMF |
| | `SMO_BOUNDARY_LAYER_RATIO` | 2.4 | Boundary layer of the sliding function |
| | `SMO_EMF_LPF_CUTOFF_RATIO` | 5.0 | Low-pass cut-off for the estimated back-EMF |
| | `PLL_DAMPING_RATIO` / `PLL_NATURAL_FREQ_RAD_PER_S` | 1.0 / 300 rad/s | PLL damping and natural frequency |
| Protection | `PROTECT_OVERCURRENT_TRIP_A` | 20 A | Software over-current threshold |
| | `PROTECT_OVERVOLTAGE_V` / `PROTECT_UNDERVOLTAGE_V` | 26 V / 10 V | Bus voltage limits |
| Potentiometer | `SPEED_POT_OFF_VOLTAGE_V` / `SPEED_POT_HYSTERESIS_V` | 0.4 V / 0.1 V | Stop (and clear-fault) threshold and hysteresis |
| | `SPEED_POT_MIN_VOLTAGE_V` / `SPEED_POT_MAX_VOLTAGE_V` | 0.5 V / 2.5 V | Linear speed range |

Temperature limits (`BOARD_INVERTER_OVERTEMPERATURE_C` 120 °C, `BOARD_MCU_OVERTEMPERATURE_C` 80 °C) and the sensing coefficients are in `src/board/ZF_EVB_L24V1.h`.
