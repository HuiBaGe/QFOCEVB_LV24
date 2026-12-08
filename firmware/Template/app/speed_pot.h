/**
 * \file speed_pot.h
 * \brief 电位计调速: 滤波、带迟滞启停、线性映射转速与回零清故障
 *        Speed potentiometer: filtering, hysteresis enable, linear RPM mapping & zero-return fault clear
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 映射律 | Mapping (config in foc_config.h):
 *   使能迟滞 | Hysteresis: V >= V_off + V_hyst -> ON,  V < V_off -> OFF & clear fault
 *   线性区   | Linear map: n = clamp(n_min + (V - V_min)*(n_max - n_min)/(V_max - V_min), n_min, n_max)
 *     其中 n_min = IF_SWITCH_SPEED_RPM, n_max = SPEED_MAX_RPM
 */
#ifndef SPEED_POT_H
#define SPEED_POT_H

#include <stdint.h>

typedef struct
{
    uint8_t is_filter_primed; /* 1 = 滤波器已装入首值 | 1 = LPF primed */
    int16_t adc_filtered;     /* 低通后的 ADC 原始码 | Filtered ADC code */
    float voltage_v;          /* 电位计电压 [V] | Filtered pot voltage [V] */
    uint8_t is_enabled;       /* 1 = 使能调速; 0 = 停机 | 1 = enabled, 0 = off */
    int32_t speed_rpm;        /* 下发目标转速 [rpm] | Commanded target speed [rpm] */
} speed_pot_t;

/* volatile 保留 LTO 下的调试可见性 | volatile keeps symbol watchable under LTO */
extern volatile speed_pot_t g_speed_pot;

void speed_pot_init(void);             /* 复位调速状态 | Reset state */
void speed_pot_task_100ms(void);       /* 100ms 周期调速与回零清障 | 100ms update & fault clear */
float speed_pot_get_voltage_v(void);   /* 读取电位计电压 [V] | Get filtered voltage [V] */
uint8_t speed_pot_is_enabled(void);    /* 读取使能状态 | Get enable flag */
int32_t speed_pot_get_speed_rpm(void); /* 读取当前目标转速 [rpm] | Get commanded RPM */

#endif /* SPEED_POT_H */
