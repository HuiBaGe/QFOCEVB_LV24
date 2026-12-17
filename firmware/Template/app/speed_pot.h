/**
 * \file speed_pot.h
 * \brief 电位计调速: 滤波、带迟滞启停、线性映射转速与回零清故障
 *        Speed potentiometer: filtering, hysteresis enable, linear RPM mapping & zero-return fault clear
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 映射律 | Mapping (config in foc_config.h):
 *   使能迟滞 | Hysteresis: V >= V_off + V_hyst -> ON,  V < V_off -> OFF & clear fault
 *   线性区   | Linear map: n = clamp(n_min + (V - V_min)*(n_max - n_min)/(V_max - V_min), n_min, n_max)
 *     其中 n_min = SPEED_POT_MIN_RPM, n_max = SPEED_MAX_RPM
 *
 * 与接口的配合 | Coexistence with the API:
 *   电位计停在零位时不干预电机 (不调用 motor_ctrl_set_target), 接口 (应用请求 / C 接口) 可以调速、定位
 *   | at zero the pot leaves the motor alone, the API may command speed or position
 *   电位计转起来后由电位计调速, 回零下发一次 0 停机
 *   | turned up it commands the speed; returning to zero commands a stop once
 * 接管 | Override: 接口请求到来时电位计不在零位, 调用 speed_pot_set_override(): 电位计暂停下发,
 *   回零后交还控制权 | a request that arrives with the pot up suspends the pot until it returns to zero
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
    uint8_t is_overridden;    /* 1 = 接口请求接管中, 电位计不下发 | 1 = an API request holds control */
    uint8_t was_enabled;      /* 上一次任务时电位计处于使能 (回零沿检测) | Pot was enabled last task */
} speed_pot_t;

/* volatile 保留 LTO 下的调试可见性 | volatile keeps symbol watchable under LTO */
extern volatile speed_pot_t g_speed_pot;

void speed_pot_init(void);             /* 复位调速状态 | Reset state */
void speed_pot_task_100ms(void);       /* 100ms 周期调速与回零清障 | 100ms update & fault clear */
void speed_pot_set_override(void);     /* 接口运动请求接管电位计 (电位计回零后自动解除) | Take over from the pot */
float speed_pot_get_voltage_v(void);   /* 读取电位计电压 [V] | Get filtered voltage [V] */
uint8_t speed_pot_is_enabled(void);    /* 读取使能状态 | Get enable flag */
int32_t speed_pot_get_speed_rpm(void); /* 读取当前目标转速 [rpm] | Get commanded RPM */

#endif /* SPEED_POT_H */
