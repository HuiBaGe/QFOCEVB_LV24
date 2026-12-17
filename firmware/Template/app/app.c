/**
 * \file app.c
 * \brief 应用层初始化与 20kHz 快环桥接 (ADC 原始码 -> 物理量 -> 编码器帧 -> FOC -> 示波器日志)
 *        Application init & 20kHz fast-loop bridge (raw ADC -> SI units -> encoder frame -> FOC -> scope log)
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#include "app.h"
#include "app_dev.h"
#include "app_setup.h"
#include "adcMeas.h"
#include "motorCtrlPwm.h"
#include "motor_ctrl.h"
#include "speed_pot.h"
#include "app_request.h"
#include "kth5502.h"

void app_init(void)
{
    kth5502_init(); /* 编码器驱动状态与 CRC 表 (芯片配置在主循环里做) | Encoder driver state */
    adc_meas_init();
    motor_ctrl_pwm_init();
    speed_pot_init();
    app_request_init();
}

/* 主循环 1ms 任务: 编码器上电延时结束后配置芯片 (连续测量模式、CRC 格式识别), 之后由快环周期读数
 * | Main-loop 1 ms task: encoder bring-up (power-up delay, chip config, CRC detection) */
void app_task_1ms(void)
{
    kth5502_poll_1ms();
}

/* 20kHz 电流环入口 | 20kHz fast-loop entry:
 *   ia   = -(adc_ch0 - offset_ch0) * current_a_per_lsb   (反相低边采样 | inverting low-side shunt)
 *   ib   = -(adc_ch1 - offset_ch1) * current_a_per_lsb
 *   ic   = -ia - ib                                      (三相平衡 | ia + ib + ic = 0)
 *   vbus = adc_vbus * vbus_v_per_lsb
 *   编码器: 本拍在快环里读到的角度帧 (raw / valid / Status.Roll_cnt) 一起交给控制器
 *   | plus this tick's encoder frame read in the fast loop (kth5502_sample) */
void app_execute_adc_isr(void)
{
    const volatile adc_meas_t *adc = &g_adc_meas;
    const float ia = -((float)(adc->current_channel0_adc - adc->current_channel0_offset_adc) * adc->current_a_per_lsb);
    const float ib = -((float)(adc->current_channel1_adc - adc->current_channel1_offset_adc) * adc->current_a_per_lsb);
    const float ic = -ib - ia;
    const float vbus = (float)adc->vbus_adc * adc->vbus_v_per_lsb;

    motor_ctrl_set_feedback(ia, ib, ic, vbus, g_kth5502.raw, g_kth5502.valid,
                            (uint8_t)(g_kth5502.status & KTH5502_ST_ROLL_MASK));
    motor_ctrl_isr();

#if (APP_SCOPE_LOG_ENABLE != 0)
    /* JustFloat 4 通道波形输出 (可按需替换通道变量) | 4-ch JustFloat scope stream */
    app_dev_scope_log_isr(g_motor_ctrl.ia, g_motor_ctrl.ib, g_motor_ctrl.ic, g_motor_ctrl.theta_e_rad);
#endif
}
