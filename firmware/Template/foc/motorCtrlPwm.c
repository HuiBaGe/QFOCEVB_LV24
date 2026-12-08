/**
 * \file motorCtrlPwm.c
 * \brief PWM 发波输出级实现 | PWM output stage implementation
 * \layer 控制算法层 (foc/) 输出级 | Control output stage
 */
#include "motorCtrlPwm.h"
#include "defines.h"
#include "ZF_EVB_L24V1.h"

/* 请求使能后延时开桥臂的 PWM 周期数 (确保首拍占空比先写入) | Delay cycles before enabling outputs */
#define MOTOR_CTRL_PWM_ENABLE_DELAY_CYCLES (5u)

motor_ctrl_pwm_t g_motor_ctrl_pwm;

void motor_ctrl_pwm_init(void)
{
    uint8_t phase;

    for (phase = 0U; phase < 3U; phase++)
    {
        g_motor_ctrl_pwm.compare_ticks[phase] = 0.0f;
        g_motor_ctrl_pwm.compare_value[phase] = 0U;
    }
    g_motor_ctrl_pwm.period_ticks = (float)PWM_PERIOD_TICKS;
    g_motor_ctrl_pwm.half_period_ticks = (float)PWM_HALF_PERIOD_TICKS;
    g_motor_ctrl_pwm.compare_max_ticks = PWM_COMPARE_MAX_TICKS;
    g_motor_ctrl_pwm.compare_min_ticks = PWM_COMPARE_MIN_TICKS;
    g_motor_ctrl_pwm.enable_delay_count = 0U;
}

void motor_ctrl_pwm_enable(void)
{
    g_motor_ctrl_pwm.enable_delay_count = MOTOR_CTRL_PWM_ENABLE_DELAY_CYCLES;
}

void motor_ctrl_pwm_disable(void)
{
    g_motor_ctrl_pwm.enable_delay_count = 0U;
    BOARD_PWM_OUTPUT_DISABLE();
}

void motor_ctrl_pwm_generate(const float duty[3])
{
    float *compare_ticks = g_motor_ctrl_pwm.compare_ticks;
    const float period_ticks = g_motor_ctrl_pwm.period_ticks;

    /* compare_ticks[i] = duty[i] * PWM_PERIOD_TICKS */
    compare_ticks[0] = duty[0] * period_ticks;
    compare_ticks[1] = duty[1] * period_ticks;
    compare_ticks[2] = duty[2] * period_ticks;

    /* 板级完成限幅取整并写影子寄存器 | Board layer clamps, rounds and writes timer compare regs */
    zf_evb_l24v1_write_pwm_compare();
}

float motor_ctrl_pwm_get_max_duty(void)
{
    /* max_duty = PWM_COMPARE_MAX_TICKS / PWM_PERIOD_TICKS */
    return g_motor_ctrl_pwm.compare_max_ticks / g_motor_ctrl_pwm.period_ticks;
}
