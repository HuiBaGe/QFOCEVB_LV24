/**
 * \file speed_pot.c
 * \brief 电位计调速实现 | Speed potentiometer implementation
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#include "speed_pot.h"
#include "adcMeas.h"
#include "motor_ctrl.h"
#include "foc_config.h"
#include "app_setup.h"

/* 100ms 周期整数低通移位 K = 2: tau ~= (2^2 - 1) * 100ms = 300ms | LPF shift (tau ~= 300ms) */
#define SPEED_POT_ADC_LOWPASS_SHIFT (2)

volatile speed_pot_t g_speed_pot;

/* 电压 -> 转速线性映射并钳位 | Linear voltage-to-RPM map with clamp:
 *   n = clamp(n_min + (V - V_min) * (n_max - n_min) / (V_max - V_min), n_min, n_max) */
static int32_t speed_pot_voltage_to_rpm(float voltage_v)
{
    const float speed_min_rpm = (float)SPEED_POT_MIN_RPM;
    const float speed_max_rpm = (float)SPEED_MAX_RPM;
    const float slope_rpm_per_v = (speed_max_rpm - speed_min_rpm) / (SPEED_POT_MAX_VOLTAGE_V - SPEED_POT_MIN_VOLTAGE_V);
    float speed_rpm = speed_min_rpm + (voltage_v - SPEED_POT_MIN_VOLTAGE_V) * slope_rpm_per_v;

    if (speed_rpm < speed_min_rpm)
    {
        speed_rpm = speed_min_rpm;
    }
    if (speed_rpm > speed_max_rpm)
    {
        speed_rpm = speed_max_rpm;
    }
    return (int32_t)speed_rpm;
}

void speed_pot_init(void)
{
    g_speed_pot.is_filter_primed = 0U;
    g_speed_pot.adc_filtered = 0;
    g_speed_pot.voltage_v = 0.0f;
    g_speed_pot.is_enabled = 0U;
    g_speed_pot.speed_rpm = 0;
    g_speed_pot.is_overridden = 0U;
    g_speed_pot.was_enabled = 0U;
}

void speed_pot_set_override(void)
{
    g_speed_pot.is_overridden = 1U;
}

void speed_pot_task_100ms(void)
{
    const int16_t adc_raw = g_adc_meas.speed_pot_adc;
    const float on_threshold_v = SPEED_POT_OFF_VOLTAGE_V + SPEED_POT_HYSTERESIS_V;

    /* 1) 一阶低通 (首次直接装载首值) | 1st-order LPF (prime on first call) */
    if (g_speed_pot.is_filter_primed == 0U)
    {
        g_speed_pot.adc_filtered = adc_raw;
        g_speed_pot.is_filter_primed = 1U;
    }
    else
    {
        APP_LOWPASS_SHIFT_ROUND(g_speed_pot.adc_filtered, adc_raw, SPEED_POT_ADC_LOWPASS_SHIFT);
    }

    /* 2) ADC -> 电压 | Convert to voltage: V = adc_filtered * (Vref / FS) */
    g_speed_pot.voltage_v = (float)g_speed_pot.adc_filtered * g_adc_meas.voltage_v_per_lsb;

    /* 3) 迟滞启停判断 | Hysteresis on/off */
    if (g_speed_pot.is_enabled == 0U)
    {
        if (g_speed_pot.voltage_v >= on_threshold_v)
        {
            g_speed_pot.is_enabled = 1U;
        }
    }
    else if (g_speed_pot.voltage_v < SPEED_POT_OFF_VOLTAGE_V)
    {
        g_speed_pot.is_enabled = 0U;
    }

    /* 4) 下发目标转速 | Dispatch target speed
     *    电位计转过开启阈值才下发; 回零时下发一次 0 (停机), 之后停在零位不再干预, 接口 / 应用可以自己控制电机
     *    接管期间 (接口请求到来时电位计不在零位) 不下发, 电位计回零后交还控制权 (此时按回零停机处理)
     *    | The pot commands only while it is turned up, plus one 0 when it returns to zero; at zero it
     *    leaves the motor to the API. While overridden (a request arrived with the pot up) it waits
     *    for the pot to return to zero */
    if (g_speed_pot.is_overridden != 0U)
    {
        if (g_speed_pot.voltage_v < SPEED_POT_OFF_VOLTAGE_V)
        {
            g_speed_pot.is_overridden = 0U;
        }
    }
    else if ((g_speed_pot.is_enabled != 0U) || (g_speed_pot.was_enabled != 0U))
    {
        g_speed_pot.speed_rpm = (g_speed_pot.is_enabled != 0U) ? speed_pot_voltage_to_rpm(g_speed_pot.voltage_v) : 0;
        motor_ctrl_set_target(g_speed_pot.speed_rpm);
    }
    g_speed_pot.was_enabled = g_speed_pot.is_enabled;

    /* 6) 回零清锁存故障 | Clear latched fault when returned below V_off */
    if ((g_speed_pot.voltage_v < SPEED_POT_OFF_VOLTAGE_V) && (motor_ctrl_get_fault() != 0U))
    {
        motor_ctrl_clear_fault();
    }
}

float speed_pot_get_voltage_v(void) { return g_speed_pot.voltage_v; }
uint8_t speed_pot_is_enabled(void) { return g_speed_pot.is_enabled; }
int32_t speed_pot_get_speed_rpm(void) { return g_speed_pot.speed_rpm; }
