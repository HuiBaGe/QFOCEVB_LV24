/**
 * \file defines.h
 * \brief TIMER0 / PWM 时序常量与工程编码规范 | TIMER0 / PWM timing constants & coding rules
 * \layer 控制层 (foc/) 与板级层 (src/board/) 共用 | Shared by Control (foc/) and Board (src/board/)
 *
 * 编码规范 | Coding Conventions:
 *   - 命名 | Naming : 宏 UPPER_SNAKE, 类型 lower_snake_t, 函数/变量 lower_snake, 跨文件全局 g_
 *   - 单位 | Units  : 物理量带单位后缀 (_MS _S _NS _HZ _A _V _OHM _RPM _ADC), "每" 写 _PER_
 *   - 控制流 | Flow : 全工程禁用 goto (用 if/else 结构) | No goto statements anywhere
 */
#ifndef DEFINES_H
#define DEFINES_H

#include <stdint.h>

/* ---- TIMER0 中心对齐 PWM 时基 | Center-aligned PWM timebase ----
 * 周期计数 | Period ticks: PWM_PERIOD_TICKS = TIMER_CLOCK_HZ / (2 * PWM_FREQUENCY_HZ) */
#define TIMER_CLOCK_HZ (120000000u)                           /* TIMER0 计数时钟 [Hz] | Timer clock [Hz] */
#define PWM_FREQUENCY_HZ (20000u)                             /* PWM 与电流环频率 [Hz] | PWM & current-loop freq [Hz] */
#define PWM_PERIOD_TICKS (TIMER_CLOCK_HZ / (2u * PWM_FREQUENCY_HZ)) /* 占空比满量程 [tick] | Full-scale compare [tick] */
#define PWM_HALF_PERIOD_TICKS (PWM_PERIOD_TICKS / 2u)         /* 50% 占空比比较值 [tick] | 50% duty compare [tick] */
#define PWM_PERIODS_PER_MS (PWM_FREQUENCY_HZ / 1000u)         /* 每 1ms 的 PWM 周期数 | PWM ticks per 1ms */

/* ---- 互补输出死区 | Complementary output dead-time ----
 * 死区计数 | Dead-time ticks: PWM_DEADTIME_TICKS = (TIMER_CLOCK_HZ / 1e6) * PWM_DEADTIME_NS / 1000 */
#define PWM_DEADTIME_NS (300u)                                                    /* 死区时间 [ns] | Dead-time [ns] */
#define PWM_DEADTIME_TICKS ((TIMER_CLOCK_HZ / 1000000u) * PWM_DEADTIME_NS / 1000u) /* 死区计数 [tick] | Dead-time [tick] */

/* ---- 低边电流采样窗口 | Low-side current sampling window ----
 * 峰值两侧保留窗口以确保下管同时导通 | Keep low-side switches on around counter peak */
#define PWM_ADC_SAMPLE_WINDOW_TICKS (180u) /* 峰值每侧预留计数 (1.5us) [tick] | Reserve ticks per side */
#define PWM_COMPARE_MAX_TICKS ((float)(PWM_PERIOD_TICKS - PWM_ADC_SAMPLE_WINDOW_TICKS - 1u)) /* 比较值上限 [tick] | Max compare */
#define PWM_COMPARE_MIN_TICKS (0.0f)       /* 比较值下限 [tick] | Min compare */

#endif /* DEFINES_H */
