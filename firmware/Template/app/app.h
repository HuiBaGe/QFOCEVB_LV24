/**
 * \file app.h
 * \brief 应用层初始化与 20kHz 电流环入口 | Application init & 20kHz FOC fast-loop entry
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#ifndef APP_H
#define APP_H

#include <stdint.h>

void app_init(void);            /* 初始化 ADC 标定 / PWM / 电位计 | Init ADC scale, PWM & pot */
void app_execute_adc_isr(void); /* 20kHz 电流环入口 (ADC 换算 -> FOC -> 示波器帧) | Fast-loop ISR entry */

#endif /* APP_H */
