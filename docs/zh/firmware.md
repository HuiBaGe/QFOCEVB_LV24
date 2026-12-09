# 固件指南 —— GD32F303 无感 FOC

[← 返回 README](../../README.zh-CN.md) | [English](../en/firmware.md)

本文介绍 [`firmware/`](../../firmware/) 中的固件（标签 `V0.1`）：它做什么、如何编译烧录、如何运行电机，以及如何为新的电机做调试。硬件背景见[硬件说明](hardware.md)，板子的入门步骤见[快速上手](getting-started.md)。

## 目录

1. [概述](#1-概述)
2. [软件结构](#2-软件结构)
3. [编译与烧录](#3-编译与烧录)
4. [运行电机](#4-运行电机)
5. [波形输出](#5-波形输出)
6. [新电机调试五步法](#6-新电机调试五步法)
7. [故障码](#7-故障码)
8. [参数速查](#8-参数速查)

## 1. 概述

固件在板上的 GD32F303（120 MHz，20kHz 中心对齐 PWM）上运行无感 FOC：

- **位置估算** —— 滑模观测器（SMO）+ 归一化 PLL，根据相电流和逆变器输出的电压估算转子电角度与转速。
- **起动** —— 电机以 I/F 开环方式起动：先定位转子，再由频率逐渐升高的电流矢量驱动；通过**双 DQ 轴投影**把电流交接到观测器的坐标系。
- **闭环** —— `id = 0` 的 dq 电流控制加速度环。
- **转速给定** —— 板载调速电位计。
- **波形输出** —— UART 以 JustFloat 帧输出 4 个通道，波特率 4Mbps。

控制器是一个在 1ms 任务中运行的状态机：

| 状态 | 名称 | 说明 |
| --- | --- | --- |
| 0 | `IDLE` | PWM 输出关闭 |
| 1 | `ALIGN` | 以 `IF_ALIGN_CURRENT_A` 把转子拉到固定角度，保持 `IF_ALIGN_HOLD_MS` |
| 2 | `RAMP` | 开环 I/F 强拖。到达切换转速后等待观测器收敛（`IF_CONVERGE_*`），然后把电流投影到观测器的 dq 坐标系，并把投影得到的 d 轴电流按 `IF_SWITCH_ID_RAMP_MS` 递减到 0 |
| 4 | `RUN` | 闭环调速运行 |
| 5 | `DECELERATION` | 按斜率减速到静止，然后回到 `IDLE` |
| 6 | `FAULT` | 故障锁存，PWM 输出关闭；通过电位计清除 |

快环在 TIMER0 更新中断中以 20kHz 运行：ADC 原始码 → 相电流与母线电压 → 电流环与观测器 → SVPWM。主循环运行 1ms 任务（速度环、状态机、UART 发送）、100ms 任务（电位计、温度监测、故障 LED）和 1s 心跳，并喂独立看门狗。

## 2. 软件结构

```text
firmware/
├── Template/
│   ├── main.c、gd32f30x_it.c、systick.c   ← 应用入口、中断处理、时基
│   ├── app/                 ← 应用层：app、app_dev（UART DMA 队列、波形帧、刹车处理）、speed_pot、systime
│   ├── foc/                 ← 控制层：motor_ctrl（状态机、双闭环）、foc_smo（SMO + PLL）、foc_if（I/F 起动）、
│   │                           foc_pi、foc_svpwm、foc_transform、foc_math，以及 foc_config.h（全部电机与算法参数）
│   ├── src/board/           ← 板级层：ZF_EVB_L24V1（引脚、PWM、ADC、UART）、adcMeas、NTC 表
│   ├── src/encoder/         ← KTH5502 编码器驱动 —— 有感 FOC 开发中，尚未加入编译
│   ├── Keil5_project/       ← Keil MDK 工程（ARM Compiler 6）与 J-Link 工具脚本
│   └── GCC_project/         ← Makefile、链接脚本、启动文件、build.bat / download.bat
└── Firmware/                ← 驱动层：GD32F30x 标准外设库与 CMSIS
```

算法的全部参数集中在一个头文件 `foc/foc_config.h` 中。与板子相关的部分 —— 引脚分配、采样电阻与分压参数、温度阈值 —— 都在 `src/board/ZF_EVB_L24V1.h` 中，因此换到别的板子时只需替换板级层，控制代码可以复用。

## 3. 编译与烧录

两个工程编译的是同一份源码：

| 工程 | 路径 | 工具链 |
| --- | --- | --- |
| Keil MDK | `firmware/Template/Keil5_project/Project.uvprojx`（目标 `GD32F303_FOC`） | ARM Compiler 6、GigaDevice GD32F30x DFP |
| GCC | `firmware/Template/GCC_project/`（`build.bat` 或 `make`） | arm-none-eabi-gcc、GNU make 4.0 以上 |

- **Keil** —— 打开工程、编译，然后用调试器下载。工程按 J-Link 配置，请在调试设置中选择自己的调试器。
- **GCC** —— `build.bat` 生成 `build\Project.hex`、`.bin` 和 `.elf`；`build.bat flash` 用 J-Link 烧录 hex。详细说明（中文）见 [GCC_project/README.md](../../firmware/Template/GCC_project/README.md)。

固件是从 `0x08000000` 起始的单一镜像（256KB Flash、48KB RAM），没有 bootloader，板上 `BOOT0` 接地。镜像很小 —— 按 GCC 编译说明中的数据，约占 15KB Flash 和 3.6KB RAM。

两个工程选择的器件都是 `GD32F303RC`。板上使用的是 `GD32F303CCT6`，两者的 Flash 和 RAM 相同，固件可以直接运行。

## 4. 运行电机

1. **首次启动前**：默认参数是作者参考电机（3505）的数值。请先填写你所用电机的参数（见第 6 节第 1 步），并使用带限流的电源。
2. 电位计拧到最低（低于 0.4V）后给板子上电。无故障时用户 LED 以 1Hz 慢闪；有锁存故障时以 5Hz 快闪。
3. 拧高电位计。达到 0.5V 后控制器起动电机；0.5 – 2.5V 线性对应闭环最低转速（`IF_SWITCH_SPEED_RPM`，默认 2000rpm）到 `SPEED_MAX_RPM`（默认 10000rpm）。
4. 把电位计拧回 0.4V 以下即可停机，同时清除锁存的故障。

## 5. 波形输出

`USART0` 在 PB6（TX）、PB7（RX）上每个电流环周期发送一个 JustFloat 帧 —— 4 个 32 位浮点数加帧尾 `0x7F800000` —— 波特率 4000000，8N1。发送队列满时整帧丢弃，因此不会破坏帧同步。默认通道是 `app_execute_adc_isr()`（`firmware/Template/app/app.c`）中调用 `app_dev_scope_log_isr()` 时传入的参数：`I0 = ia`、`I1 = ib`、`I2 = ic`、`I3 = observer.theta`。

1. 接入 3.3V USB-TTL 模块：模块 RX ← PB6（H2 第 7 脚），模块 TX → PB7（H2 第 5 脚），GND → 第 3 脚。
2. 在 VOFA+ 中选择协议 **JustFloat**、对应串口，波特率 4000000。

用这种方法采集的两张波形：

![三相电流：定位、I/F 强拖、投影切换与闭环运行](../images/waveform_phase_currents.png)

*三相电流 —— 转子定位、I/F 强拖、投影切换，然后闭环运行。*

![SMO 估算的电角度](../images/waveform_smo_theta.png)

*SMO 估算的电角度（`observer.theta`），0 ~ 2π 的锯齿波，频率随转速变化。*

## 6. 新电机调试五步法

所有电机与算法参数集中在 `firmware/Template/foc/foc_config.h`，下面的“第 N 节”指该文件中的分节。

### 第 1 步：填写电机与保护参数

1. **电机参数**（第 1 节；参考电机 3505 的取值见第 8 节）：
   - `MOTOR_POLE_PAIRS`：极对数 `P`
   - `SPEED_MAX_RPM`：目标最高转速
   - `MOTOR_RESISTANCE_OHM`：相电阻 `Rs = R_LL / 2`（万用表或电桥测任意两相，再除以 2）
   - `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H`：相电感 `L = L_LL / 2`（表贴式电机取相同值）
   - `MOTOR_FLUX_LINKAGE_WB`：永磁磁链 `psi_f ≈ 5.513 / (P × Kv)`；或手转电机，测出线反电势峰峰值 `Vpp` 和电频率 `fe`，按 `psi_f = Vpp / (2 × √3 × 2π × fe)` 计算
2. **保护限值**（第 5 节）：按电源和电机设置 `PROTECT_OVERVOLTAGE_V`、`PROTECT_UNDERVOLTAGE_V`、`PROTECT_OVERCURRENT_TRIP_A`。QFOCEVB_LV24 的额定电流是 5A —— 请对照它核对这些值，以及速度环的电流限幅 `SPEED_LOOP_OUTPUT_LIMIT_A`。
3. **保守的起动电流**（第 2 节）：`IF_ALIGN_CURRENT_A`、`IF_START_CURRENT_A` 先设小，约为额定电流的 15%～25%。

### 第 2 步：静止上电自检

1. 电位计拧到最低（`< 0.4 V`），直流电源限流 `2 ~ 3 A` 上电。
2. 看 LED：**1Hz 慢闪 = 正常**；若 **5Hz 快闪**，说明存在锁存故障，查看 `g_motor_ctrl.fault`。
3. 在调试器的 Watch 窗口核对静止读数：
   - `g_motor_ctrl.vbus` 与万用表读数一致；
   - `g_motor_ctrl.ia / ib / ic` 均在 `0 ± 0.2 A` 以内；
   - 轻拧电位计，`g_speed_pot.voltage_v` 平滑变化；再拧回 `0.4 V` 以下。

### 第 3 步：核对转子定位与电流相序

把电位计拧过 `0.5 V` 起动，观察电机和 VOFA+ 波形：

1. **定位（`state = 1`）**：转子应干脆地吸住在一个角度、不抖动；吸不住就加大 `IF_ALIGN_CURRENT_A`。
2. **开环强拖（`state = 2`）**：
   - `ia / ib / ic` 应是平滑、对称的正弦波；
   - `observer.theta` 应是干净、单调的锯齿波；
   - `g_motor_ctrl.speed_rpm` 与 `g_motor_ctrl.if_ctrl.openloop_speed_rpm` 必须**同号且数值接近**。
3. **如果锯齿波杂乱，或转速符号不对**：立即停机，核对 `app/app.c` 中 `ia / ib / ic` 的通道映射和正负号。相序或极性不对，SMO 不会收敛。

### 第 4 步：调顺开环强拖与投影切换（`RAMP → RUN`）

逐项调整参数，直到控制器平稳进入 `g_motor_ctrl.state == 4 (RUN)`：

- **强拖阶段抖动或报堵转（`fault = 0x08`）**：加大 `IF_START_CURRENT_A`，或降低 `IF_OPENLOOP_ACCELERATION_RPM_PER_S`。
- **起动失败、观测器未收敛（`fault = 0x10`）**：
  - 提高 `IF_OPENLOOP_MAX_SPEED_RPM`（当前与 `IF_SWITCH_SPEED_RPM` 联动），使切换瞬间的反电动势更充足；
  - 如果估算转速滞后或漂移，调整 `SMO_SLIDING_GAIN_RATIO`（常用 `1.5 ~ 2.5`）和 `PLL_NATURAL_FREQ_RAD_PER_S`（常用 `150 ~ 400`）。
- **切换瞬间转矩凹陷或出现电流尖峰**：查看 `g_motor_ctrl.if_ctrl.switch_id_a`，并加长 `IF_SWITCH_ID_RAMP_MS`（例如 `200 ~ 400 ms`），让投影得到的 `Id` 平缓地降到 0。

### 第 5 步：整定闭环并验证全转速范围

进入 `state == 4` 后，用电位计扫过低速、中速和高速：

1. **电流环**：如果听到高频啸叫或看到电流纹波，降低 `CURRENT_LOOP_BANDWIDTH_HZ`（默认 `1000 Hz`，可试 `500 ~ 800 Hz`）。
2. **速度环**：
   - 先调 `SPEED_LOOP_KP_A_PER_RPM`：加大可使响应更快，转速超调或振荡时则减小；
   - 再调 `SPEED_LOOP_KI_A_PER_RPM_S`：加大可更快消除稳态误差，出现低频往复摆动时则减小（`Kp / Ki` 保持在 `0.1 ~ 0.5 s` 左右）。
3. **动态与电流限幅**：按负载惯量调整 `SPEED_ACCELERATION_RPM_PER_S`、`SPEED_DECELERATION_RPM_PER_S` 和 `SPEED_LOOP_OUTPUT_LIMIT_A`。
4. **最终验证**：让电机从高速快速减到零（应平稳地经历 `RUN(4) → DECELERATION(5) → IDLE(0)` 停机），然后放开电源限流做带载测试。

## 7. 故障码

`g_motor_ctrl.fault` 是一个位图。把电位计拧回 0.4V 以下即可清除锁存的故障。

| 故障码 | 含义 | 常见处置 |
| --- | --- | --- |
| `0x01` | 过流 / 硬件刹车 | 查相序、降低电流环带宽或起动电流、核对 `PROTECT_OVERCURRENT_TRIP_A` 与板上 VR1 刹车电位器 |
| `0x02` / `0x04` | 过压 / 欠压 | 查母线供电或放宽减速度（减速反灌抬升母线） |
| `0x08` | 开环失步 / 堵转 | 加大 `IF_START_CURRENT_A` 或降低 `IF_OPENLOOP_ACCELERATION_RPM_PER_S` |
| `0x10` | 起动未收敛 | 核对 `Rs / L / psi_f` 与电流相序，提高切换转速或调整 SMO / PLL |
| `0x20` | 闭环失步 | 降低加减速斜率、重新整定速度环、检查 `SPEED_LOOP_OUTPUT_LIMIT_A` |
| `0x40` | 过温 | 检查散热，查看 `g_adc_meas.inverter_temperature_decic` / `mcu_temperature_c` |

## 8. 参数速查

`foc/foc_config.h` 的出厂默认值 —— 这些是作者针对参考电机（3505）和实验电源设定的，不是通用值。

参考电机 —— 作者调试 V0.1 固件所用的 **3505** 无刷电机，默认的电机参数与它匹配。建议配套使用同款电机，烧录固件后无需修改参数，转动电位计即可运行：

![作者调试固件所用的 3505 电机](../images/motor-3505.png)

| 分组 | 参数 | 默认值 | 含义 |
| --- | --- | --- | --- |
| 电机 | `MOTOR_POLE_PAIRS` | 9 | 极对数 |
| | `SPEED_MAX_RPM` | 10000rpm | 最高机械转速 |
| | `MOTOR_RESISTANCE_OHM` | 0.083Ω | 相电阻 |
| | `MOTOR_INDUCTANCE_D_H` / `MOTOR_INDUCTANCE_Q_H` | 30µH / 33µH | d 轴 / q 轴电感 |
| | `MOTOR_FLUX_LINKAGE_WB` | 9.14 × 10⁻⁴ Wb | 永磁磁链 |
| I/F 起动 | `IF_ALIGN_CURRENT_A` / `IF_ALIGN_HOLD_MS` | 1.0A / 1000ms | 定位电流与保持时间 |
| | `IF_START_CURRENT_A` | 1.0A | 开环电流幅值 |
| | `IF_OPENLOOP_ACCELERATION_RPM_PER_S` | 1000rpm/s | 开环加速度 |
| | `IF_OPENLOOP_START_SPEED_RPM` / `IF_OPENLOOP_MAX_SPEED_RPM` | 15rpm / 2000rpm | 开环转速范围 |
| | `IF_SWITCH_SPEED_RPM` | = `IF_OPENLOOP_MAX_SPEED_RPM` | 切换转速，也是闭环最低转速 |
| | `IF_SWITCH_ID_RAMP_MS` | 200ms | 投影得到的 d 轴电流的递减时间 |
| 闭环 | `CURRENT_LOOP_BANDWIDTH_HZ` | 1000Hz | 电流环带宽（`Kp = L × ωc`，`Ki = R × ωc`） |
| | `SPEED_LOOP_KP_A_PER_RPM` / `SPEED_LOOP_KI_A_PER_RPM_S` | 0.005 / 0.025 | 速度环增益 |
| | `SPEED_LOOP_OUTPUT_LIMIT_A` | 30A | q 轴电流限幅 |
| | `SPEED_ACCELERATION_RPM_PER_S` / `SPEED_DECELERATION_RPM_PER_S` | 500 / 500rpm/s | 速度斜率 |
| 观测器 | `SMO_SLIDING_GAIN_RATIO` | 2.0 | 滑模增益（相对最大反电动势的倍数） |
| | `SMO_BOUNDARY_LAYER_RATIO` | 2.4 | 滑模函数的边界层 |
| | `SMO_EMF_LPF_CUTOFF_RATIO` | 5.0 | 反电动势低通滤波截止倍数 |
| | `PLL_DAMPING_RATIO` / `PLL_NATURAL_FREQ_RAD_PER_S` | 1.0 / 300rad/s | PLL 阻尼比与自然频率 |
| 保护 | `PROTECT_OVERCURRENT_TRIP_A` | 20A | 软件过流阈值 |
| | `PROTECT_OVERVOLTAGE_V` / `PROTECT_UNDERVOLTAGE_V` | 26V / 10V | 母线电压范围 |
| 电位计 | `SPEED_POT_OFF_VOLTAGE_V` / `SPEED_POT_HYSTERESIS_V` | 0.4V / 0.1V | 停机（兼清故障）阈值与迟滞 |
| | `SPEED_POT_MIN_VOLTAGE_V` / `SPEED_POT_MAX_VOLTAGE_V` | 0.5V / 2.5V | 线性调速范围 |

温度阈值（`BOARD_INVERTER_OVERTEMPERATURE_C` 120℃、`BOARD_MCU_OVERTEMPERATURE_C` 80℃）和采样换算系数在 `src/board/ZF_EVB_L24V1.h` 中。
