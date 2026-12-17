/**
 * \file app.h
 * \brief 应用层初始化与 20kHz 电流环入口 | Application init & 20kHz FOC fast-loop entry
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#ifndef APP_H
#define APP_H

#include <stdint.h>

void app_init(void);            /* 初始化编码器驱动 / ADC 标定 / PWM / 电位计 / 请求信箱 | Init encoder, ADC scale, PWM, pot & mailbox */
void app_task_1ms(void);        /* 主循环 1ms 任务 (编码器上电配置) | Main-loop 1 ms task (encoder bring-up) */
void app_execute_adc_isr(void); /* 20kHz 电流环入口 (ADC 换算 + 编码器帧 -> FOC -> 示波器帧) | Fast-loop ISR entry */

#endif /* APP_H */
