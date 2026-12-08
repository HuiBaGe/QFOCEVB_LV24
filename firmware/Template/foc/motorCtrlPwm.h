/**
 * \file motorCtrlPwm.h
 * \brief PWM 发波输出级: 占空比 -> 定时器比较值与桥臂使能控制
 *        PWM output stage: duty cycle -> timer compare ticks and bridge output enable
 * \layer 控制算法层 (foc/) 输出级, 经板级写定时器 | Control output stage -> Board timer
 *
 * 换算 | Conversion:
 *   compare_ticks = duty * PWM_PERIOD_TICKS
 *   max_duty      = PWM_COMPARE_MAX_TICKS / PWM_PERIOD_TICKS
 */
#ifndef MOTORCTRLPWM_H
#define MOTORCTRLPWM_H

#include <stdint.h>

typedef struct
{
    float compare_ticks[3];             /* 三相比较值 (限幅前) [tick] | Unclamped compare ticks */
    volatile uint32_t compare_value[3]; /* 实际写入寄存器的比较值 [tick] | Latched compare values */
    float period_ticks;                 /* 占空比满量程 [tick] | Full-scale period ticks */
    float compare_max_ticks;            /* 比较值上限 [tick] | Max compare ticks */
    float compare_min_ticks;            /* 比较值下限 [tick] | Min compare ticks */
    float half_period_ticks;            /* 50% 占空比比较值 [tick] | 50% duty ticks */
    uint8_t enable_delay_count;         /* 延时开启桥臂的剩余拍数 | Remaining delay cycles before enable */
} motor_ctrl_pwm_t;

extern motor_ctrl_pwm_t g_motor_ctrl_pwm;

void motor_ctrl_pwm_init(void);                     /* 初始化发波模块并关闭输出 | Init PWM state (output off) */
void motor_ctrl_pwm_generate(const float duty[3]);  /* 占空比 -> 比较值并写寄存器 | Convert duty and update timer */
float motor_ctrl_pwm_get_max_duty(void);            /* 最大可用占空比 [0..1] | Max linear duty [0..1] */
void motor_ctrl_pwm_enable(void);                   /* 请求延时开启桥臂输出 | Request delayed bridge enable */
void motor_ctrl_pwm_disable(void);                  /* 立即关断桥臂输出 | Immediately disable bridge output */

#endif /* MOTORCTRLPWM_H */
