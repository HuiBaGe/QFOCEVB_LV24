/**
 * \file systime.h
 * \brief 系统时基 (每个 PWM 周期 +1 的 32 位计数) | System timebase (32-bit PWM-tick counter)
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 换算 | Conversion: t [ms] = tick_count / PWM_PERIODS_PER_MS
 */
#ifndef SYSTIME_H
#define SYSTIME_H

#include <stdint.h>

typedef struct
{
    uint32_t tick_count; /* 上电累计 PWM 周期数 | Elapsed PWM cycles since boot */
} systime_t;

/* volatile 保留 LTO 下的调试可见性 | volatile keeps symbol watchable under LTO */
extern volatile systime_t g_systime;

void systime_increment(void);   /* 每个 PWM 周期 +1 (中断内调用) | Increment in PWM ISR */
uint32_t systime_get_u32(void); /* 读取 32 位计数 | Read 32-bit tick count */
uint16_t systime_get_u16(void); /* 读取低 16 位计数 | Read low 16-bit tick count */

#endif /* SYSTIME_H */
