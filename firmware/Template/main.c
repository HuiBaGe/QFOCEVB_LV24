/**
 * \file main.c
 * \brief 有感 FOC 主程序: 系统初始化与主循环任务调度 (1ms / UART TX / 100ms / 1s)
 *        Sensor-based FOC main entry: system init & main-loop task scheduler
 * \layer 应用层顶层 | Top of Application Layer
 *
 * 四层架构 | 4-Layer Architecture:
 *   应用层 | App     : main.c, gd32f30x_it.c, app/ (app, app_dev, speed_pot, app_request, systime)
 *   控制层 | Control : foc/ (motor_ctrl, foc_enc, foc_enc_calib, foc_pi, foc_svpwm, foc_transform, foc_math, motorCtrlPwm)
 *   板级层 | Board   : src/board/ (ZF_EVB_L24V1, adcMeas, ntc_10k_3380), src/encoder/ (kth5502)
 *   驱动层 | Driver  : Firmware/ (GD32F30x SDK & CMSIS)
 *
 * 调用链 | Execution Flow:
 *   快环 20kHz : TIMER0_UP_IRQ -> zf_evb_l24v1_timer0_irq_handler -> kth5502_sample + app_execute_adc_isr -> motor_ctrl_isr -> SVPWM
 *   慢环主循环 : WDG feed -> app_request_task -> motor_ctrl_task (1ms) -> app_dev_uart_tx_task -> 100ms (pot/temp/fault LED) -> 1s (heartbeat)
 *
 * 控制入口 | Control entry points:
 *   电位计调速 (APP_SPEED_POT_ENABLE), C 接口 motor_ctrl_set_target / motor_ctrl_set_position / 编码器校准,
 *   或调试器直接写请求信箱 g_app_request (见 app/app_request.h) | pot, C API, or the request mailbox
 */
#include "gd32f30x.h"
#include "systick.h"
#include "main.h"
#include "app_dev.h"
#include "app.h"
#include "app_setup.h"
#include "app_request.h"
#include "speed_pot.h"
#include "adcMeas.h"
#include "motor_ctrl.h"
#include "ZF_EVB_L24V1.h"
#include <stdio.h>

/* 调试自启开关 (1 = 上电自动起动, 与电位计互斥) | Debug auto-start switch (mutually exclusive with pot) */
#define APP_AUTO_START_ENABLE (0u)
#define APP_AUTO_START_TARGET_RPM (1000u)

#define MAIN_TASK_100MS_TICKS (100u) /* 100ms 任务分频 [ms] | 100ms task divider */
#define MAIN_TASK_1S_TICKS (1000u)   /* 1s 心跳分频 [ms] | 1s heartbeat divider */
#define MAIN_NTC_LOWPASS_SHIFT (4)   /* NTC 低通移位 K=4: tau ~= (2^4 - 1)*100ms = 1.5s */

static inline void app_led_set(uint8_t is_on)
{
    if (is_on != 0U)
    {
        BOARD_LED_ON();
    }
    else
    {
        BOARD_LED_OFF();
    }
}

/* 独立看门狗初始化 (寄存器直写, 调试暂停冻结, 超时 ~500ms) | Init independent watchdog (~500ms) */
static void app_watchdog_init(void)
{
    DBG_CTL0 |= DBG_CTL0_FWDGT_HOLD;
    FWDGT_CTL = FWDGT_WRITEACCESS_ENABLE;
    FWDGT_PSC = APP_WATCHDOG_PRESCALER;
    FWDGT_RLD = APP_WATCHDOG_RELOAD;
    FWDGT_CTL = FWDGT_KEY_RELOAD;
    FWDGT_CTL = FWDGT_KEY_ENABLE;
}

/* 100ms 慢任务: 电位计调速 + 温度滤波与过温保护 + 故障 5Hz 快闪 | 100ms task: pot, temp/OT & fault blink */
static void app_task_100ms(uint8_t *is_fault_led_on)
{
#if (APP_SPEED_POT_ENABLE != 0)
    speed_pot_task_100ms();
#endif

    APP_LOWPASS_SHIFT_ROUND(g_adc_meas.ntc_adc_filtered, APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_NTC), MAIN_NTC_LOWPASS_SHIFT);
    g_adc_meas.inverter_temperature_decic = zf_evb_l24v1_ntc_adc_to_temperature((uint16_t)g_adc_meas.ntc_adc_filtered);
    g_adc_meas.mcu_temperature_c = zf_evb_l24v1_mcu_adc_to_temperature((uint16_t)g_adc_meas.mcu_temperature_adc);

    if ((g_adc_meas.inverter_temperature_decic > (int16_t)(BOARD_INVERTER_OVERTEMPERATURE_C * 10)) ||
        (g_adc_meas.mcu_temperature_c > (int16_t)BOARD_MCU_OVERTEMPERATURE_C))
    {
        if (motor_ctrl_is_running() != 0U)
        {
            motor_ctrl_trip_fault(MOTOR_CTRL_FAULT_OVERTEMPERATURE);
        }
    }

    if (motor_ctrl_get_fault() != 0U)
    {
        *is_fault_led_on = (uint8_t)(!*is_fault_led_on);
        app_led_set(*is_fault_led_on);
    }
}

/* 1s 慢任务: 无故障时 LED 慢闪心跳 | 1s task: heartbeat LED when fault-free */
static void app_task_1s(uint8_t *is_led_on)
{
    static uint8_t _count = 0;
    *is_led_on = (uint8_t)(!*is_led_on);
    if (motor_ctrl_get_fault() == 0U)
    {
        app_led_set(*is_led_on);
    }
    _count++;
    if (_count >= 4)
    {
        _count = 4;
        
    }
}

int main(void)
{
    uint8_t is_led_on = 0U;
    uint8_t is_fault_led_on = 0U;
    uint8_t last_tick;
    uint16_t counter_100ms = 0U;
    uint16_t counter_1s = 0U;

    /* 使能 Cortex-M4 单精度 FPU (CP10/CP11 全访问) | Enable single-precision FPU */
    SCB->CPACR |= ((3UL << (10U * 2U)) | (3UL << (11U * 2U)));

    /* 初始化顺序: 标定/PWM/电位计 -> 电机控制器 -> 板级外设(开中断) -> 看门狗 | Init sequence */
    app_init();
    motor_ctrl_init();
    app_dev_init();

    BOARD_LED_ON();
    for (volatile uint32_t delay_count = 0U; delay_count < 1000U; delay_count++)
    {
    }
    BOARD_LED_OFF();

#if (APP_AUTO_START_ENABLE != 0)
    for (volatile uint32_t delay_count = 0U; delay_count < 200000U; delay_count++)
    {
    }
    motor_ctrl_set_target(APP_AUTO_START_TARGET_RPM);
#endif

    app_watchdog_init();

    last_tick = motor_ctrl_get_tick();
    while (1)
    {
        /* 仅在主循环喂狗 (主循环卡死即复位) | Feed watchdog in main loop only */
        FWDGT_CTL = FWDGT_KEY_RELOAD;

        app_request_task(); /* 调试器 / 应用写 g_app_request 下发的命令 | Handle mailbox requests */
        motor_ctrl_task();
        app_dev_uart_tx_task();

        {
            const uint8_t current_tick = motor_ctrl_get_tick();

            if (current_tick != last_tick)
            {
                last_tick = current_tick;

                app_task_1ms();

                /* app_dev_uart_echo_test(); */ /* 串口收发队列联调回环开关 | Optional UART echo test */

                if (++counter_100ms >= MAIN_TASK_100MS_TICKS)
                {
                    counter_100ms = 0U;
                    app_task_100ms(&is_fault_led_on);
                }
                if (++counter_1s >= MAIN_TASK_1S_TICKS)
                {
                    counter_1s = 0U;
                    app_task_1s(&is_led_on);
                }
            }
        }
    }
}

int fputc(int ch, FILE *stream)
{
    (void)stream;
    usart_data_transmit(USART0, (uint8_t)ch);
    while (RESET == usart_flag_get(USART0, USART_FLAG_TBE))
    {
    }
    return ch;
}
