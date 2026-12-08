/**
 * \file app.c
 * \brief 应用层初始化与 20kHz 快环桥接 (ADC 原始码 -> 物理量 -> FOC -> 示波器日志)
 *        Application init & 20kHz fast-loop bridge (raw ADC -> SI units -> FOC -> scope log)
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#include "app.h"
#include "app_dev.h"
#include "adcMeas.h"
#include "motorCtrlPwm.h"
#include "motor_ctrl.h"
#include "speed_pot.h"

void app_init(void)
{
    adc_meas_init();
    motor_ctrl_pwm_init();
    speed_pot_init();
}

/* 20kHz 电流环入口 | 20kHz fast-loop entry:
 *   ia   = -(adc_ch0 - offset_ch0) * current_a_per_lsb   (反相低边采样 | inverting low-side shunt)
 *   ib   = -(adc_ch1 - offset_ch1) * current_a_per_lsb
 *   ic   = -ia - ib                                      (三相平衡 | ia + ib + ic = 0)
 *   vbus = adc_vbus * vbus_v_per_lsb */
void app_execute_adc_isr(void)
{
    const volatile adc_meas_t *adc = &g_adc_meas;
    const float ia = -((float)(adc->current_channel0_adc - adc->current_channel0_offset_adc) * adc->current_a_per_lsb);
    const float ib = -((float)(adc->current_channel1_adc - adc->current_channel1_offset_adc) * adc->current_a_per_lsb);
    const float ic = -ib - ia;
    const float vbus = (float)adc->vbus_adc * adc->vbus_v_per_lsb;

    motor_ctrl_set_feedback(ia, ib, ic, vbus);
    motor_ctrl_isr();

    /* JustFloat 4 通道波形输出 (可按需替换通道变量) | 4-ch JustFloat scope stream */
    app_dev_scope_log_isr(g_motor_ctrl.ia, g_motor_ctrl.ib, g_motor_ctrl.ic, g_motor_ctrl.observer.theta);
}
