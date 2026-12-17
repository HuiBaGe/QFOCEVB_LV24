/**
 * \file ZF_EVB_L24V1.h
 * \brief ZF_EVB_L24V1 板级定义: 引脚分配 / ADC 映射 / 硬件参数 / PWM 输出控制
 *        ZF_EVB_L24V1 board definitions: pinout, ADC mapping, hardware params & PWM output control
 * \layer 板级层 (src/board/) | Board Layer (src/board/)
 *
 * 外设概览 | Peripherals:
 *   PWM    TIMER0 CH0/1/2 互补输出: 高边 PA8/9/10, 低边 PB13/14/15 | Complementary PWM
 *   BKIN   TIMER0 BKIN = PB12 (高有效, 输入下拉) | Hardware brake (active-high, pull-down)
 *   UART0  PB6 = TX (DMA0_CH3), PB7 = RX (DMA0_CH4)
 *   LED    PC13;  DEBUG IO: PA11 / PA12;  ADC0: DMA0_CH0 (10-ch scan)
 *   ENC    KTH5502 磁编码器三线 SPI: SPI0 重映射 NSS/PA15 + SCK/PB3 + MISO/PB4 (见下方 BOARD_ENC_xxx)
 */
#ifndef ZF_EVB_L24V1_H
#define ZF_EVB_L24V1_H

#include "gd32f30x.h"

/* ---- 功能开关 | Feature switches (1 = enable, 0 = disable) ---- */
#define BOARD_BRAKE_INPUT_ENABLE (1u) /* TIMER0 BKIN 硬件刹车 | Hardware brake input */
#define BOARD_DEBUG_IO2_ENABLE (1u)   /* DEBUG IO2 (PA12) */

/* ---- PWM 输出引脚 | PWM output pins ---- */
#define BOARD_PWM_HIGH_SIDE_PORT (GPIOA)
#define BOARD_PWM_PHASE_A_HIGH_PIN (GPIO_PIN_8)  /* PA8  (TIMER0 CH0) */
#define BOARD_PWM_PHASE_B_HIGH_PIN (GPIO_PIN_9)  /* PA9  (TIMER0 CH1) */
#define BOARD_PWM_PHASE_C_HIGH_PIN (GPIO_PIN_10) /* PA10 (TIMER0 CH2) */

#define BOARD_PWM_LOW_SIDE_PORT (GPIOB)
#define BOARD_PWM_PHASE_A_LOW_PIN (GPIO_PIN_13) /* PB13 (TIMER0 CH0N) */
#define BOARD_PWM_PHASE_B_LOW_PIN (GPIO_PIN_14) /* PB14 (TIMER0 CH1N) */
#define BOARD_PWM_PHASE_C_LOW_PIN (GPIO_PIN_15) /* PB15 (TIMER0 CH2N) */

/* ---- 硬件刹车输入 | Hardware brake input (active-high, pull-down) ---- */
#define BOARD_BRAKE_INPUT_PORT (GPIOB)
#define BOARD_BRAKE_INPUT_PIN (GPIO_PIN_12) /* PB12 */

/* ---- LED & DEBUG IO ---- */
#define BOARD_LED_PORT (GPIOC)
#define BOARD_LED_PIN (GPIO_PIN_13) /* PC13 (备份域供电, 输出 <= 2MHz | backup domain, <= 2MHz) */

#define BOARD_LED_ON() (GPIO_BOP(BOARD_LED_PORT) = BOARD_LED_PIN)
#define BOARD_LED_OFF() (GPIO_BC(BOARD_LED_PORT) = BOARD_LED_PIN)

#define BOARD_DEBUG_IO1_PORT (GPIOA)
#define BOARD_DEBUG_IO1_PIN (GPIO_PIN_11) /* PA11 */
#define BOARD_DEBUG_IO2_PORT (GPIOA)
#define BOARD_DEBUG_IO2_PIN (GPIO_PIN_12) /* PA12 */

#define BOARD_DEBUG_IO1_ON() (GPIO_BOP(BOARD_DEBUG_IO1_PORT) = BOARD_DEBUG_IO1_PIN)
#define BOARD_DEBUG_IO1_OFF() (GPIO_BC(BOARD_DEBUG_IO1_PORT) = BOARD_DEBUG_IO1_PIN)
#define BOARD_DEBUG_IO2_OFF() (GPIO_BC(BOARD_DEBUG_IO2_PORT) = BOARD_DEBUG_IO2_PIN)

/* ---- UART0 (PB6/PB7 remap + DMA0 CH3/CH4) ---- */
#define BOARD_UART0_PORT (GPIOB)
#define BOARD_UART0_TX_PIN (GPIO_PIN_6) /* PB6 (USART0_TX) */
#define BOARD_UART0_RX_PIN (GPIO_PIN_7) /* PB7 (USART0_RX) */
#define BOARD_UART0_DMA (DMA0)
#define BOARD_UART0_TX_DMA_CH (DMA_CH3) /* USART0_TX = DMA0_CH3 */
#define BOARD_UART0_RX_DMA_CH (DMA_CH4) /* USART0_RX = DMA0_CH4 */

/* ---- 磁编码器 KTH5502 三线 SPI (SPI0 重映射, 同时关 JTAG 留 SWD 才能用作 GPIO/AF) ----
 * PA15/PB3/PB4 复位后是 JTDI/JTDO/NJTRST; AFIO_PCF0: SWJ_CFG = 010 (JTAG 关、SWD 开) + SPI0_REMAP = 1
 *   PA15 = SPI0_NSS -> SENB (片选, 低有效): 软件 NSS 模式, 当作普通 GPIO 输出
 *   PB3  = SPI0_SCK -> SCK : 命令字节期间切 GPIO 输出 (软件打时钟), 应答阶段切 AF 推挽 (硬件 SPI)
 *   PB4  = SPI0_MISO -> DATA: 命令字节期间切 GPIO 输出 (MCU 发命令), 应答阶段切输入 (芯片回数据) */
#define BOARD_ENC_SPI (SPI0)
#define BOARD_ENC_SPI_PRESCALE (SPI_PSC_32) /* f_sck = 120 MHz / 32 = 3.75 MHz (KTH5502 <= 5 MHz) */
#define BOARD_ENC_CSN_PORT (GPIOA)
#define BOARD_ENC_CSN_PIN (GPIO_PIN_15) /* PA15 */
#define BOARD_ENC_SCK_PORT (GPIOB)
#define BOARD_ENC_SCK_PIN (GPIO_PIN_3) /* PB3 */
#define BOARD_ENC_DATA_PORT (GPIOB)
#define BOARD_ENC_DATA_PIN (GPIO_PIN_4) /* PB4 */

#define BOARD_ENC_CSN_LOW() (GPIO_BC(BOARD_ENC_CSN_PORT) = BOARD_ENC_CSN_PIN)
#define BOARD_ENC_CSN_HIGH() (GPIO_BOP(BOARD_ENC_CSN_PORT) = BOARD_ENC_CSN_PIN)

/* ---- ADC 引脚 | ADC pins (PA0~PA7 = CH0~7, PB0 = CH8, PB1 = CH9) ---- */
#define BOARD_ADC_IA_PORT (GPIOA)
#define BOARD_ADC_IA_PIN (GPIO_PIN_1) /* PA1: OPIA (A 相电流 | Phase A current) */
#define BOARD_ADC_IB_PORT (GPIOA)
#define BOARD_ADC_IB_PIN (GPIO_PIN_2) /* PA2: OPIB (B 相电流 | Phase B current) */
#define BOARD_ADC_IBUS_PORT (GPIOA)
#define BOARD_ADC_IBUS_PIN (GPIO_PIN_0) /* PA0: IBUS (母线电流 | Bus current) */
#define BOARD_ADC_OC_PORT (GPIOA)
#define BOARD_ADC_OC_PIN (GPIO_PIN_3) /* PA3: AOCS (过流基准 | OC reference) */
#define BOARD_ADC_VA_PORT (GPIOA)
#define BOARD_ADC_VA_PIN (GPIO_PIN_4) /* PA4: AMA (A 相电压 | Phase A voltage) */
#define BOARD_ADC_VB_PORT (GPIOA)
#define BOARD_ADC_VB_PIN (GPIO_PIN_5) /* PA5: AMB (B 相电压 | Phase B voltage) */
#define BOARD_ADC_VC_PORT (GPIOA)
#define BOARD_ADC_VC_PIN (GPIO_PIN_6) /* PA6: AMC (C 相电压 | Phase C voltage) */
#define BOARD_ADC_NTC_PORT (GPIOA)
#define BOARD_ADC_NTC_PIN (GPIO_PIN_7) /* PA7: ATNC (逆变器 NTC | Inverter NTC) */
#define BOARD_ADC_SPEED_PORT (GPIOB)
#define BOARD_ADC_SPEED_PIN (GPIO_PIN_0) /* PB0: ASPEED (调速电位计 | Speed pot) */
#define BOARD_ADC_VSUP_PORT (GPIOB)
#define BOARD_ADC_VSUP_PIN (GPIO_PIN_1) /* PB1: AVSUP (母线电压 | Bus voltage) */

/* ---- ADC 基准与扫描序列 | ADC reference & regular scan sequence ---- */
#define BOARD_ADC_VREF_V (3.3f)            /* ADC 参考电压 Vref [V] | Reference voltage [V] */
#define BOARD_ADC_FULL_SCALE_ADC (4096.0f) /* 12 位满量程 [LSB] | 12-bit full scale */

typedef enum
{
    BOARD_ADC_INDEX_IA = 0,         /* PA1: 通道 0 相电流 (A 相) | Ch0 phase current (Ia) */
    BOARD_ADC_INDEX_IB,             /* PA2: 通道 1 相电流 (B 相) | Ch1 phase current (Ib) */
    BOARD_ADC_INDEX_IBUS,           /* PA0: 母线电流 | Bus current */
    BOARD_ADC_INDEX_VA,             /* PA4: A 相电压 | Phase A voltage */
    BOARD_ADC_INDEX_VB,             /* PA5: B 相电压 | Phase B voltage */
    BOARD_ADC_INDEX_VC,             /* PA6: C 相电压 | Phase C voltage */
    BOARD_ADC_INDEX_VSUP,           /* PB1: 母线电压 | Bus voltage */
    BOARD_ADC_INDEX_SPEED,          /* PB0: 调速电位计 | Speed potentiometer */
    BOARD_ADC_INDEX_NTC,            /* PA7: 逆变器 NTC | Inverter NTC */
    BOARD_ADC_INDEX_MCU_TEMPERATURE /* CH16: MCU 内部温度 | MCU internal temperature */
} board_adc_index_t;

#define BOARD_ADC_CH_IA (ADC_CHANNEL_1)
#define BOARD_ADC_CH_IB (ADC_CHANNEL_2)
#define BOARD_ADC_CH_IBUS (ADC_CHANNEL_0)
#define BOARD_ADC_CH_VA (ADC_CHANNEL_4)
#define BOARD_ADC_CH_VB (ADC_CHANNEL_5)
#define BOARD_ADC_CH_VC (ADC_CHANNEL_6)
#define BOARD_ADC_CH_VSUP (ADC_CHANNEL_9)
#define BOARD_ADC_CH_SPEED (ADC_CHANNEL_8)
#define BOARD_ADC_CH_NTC (ADC_CHANNEL_7)
#define BOARD_ADC_CH_MCU_TEMPERATURE (ADC_CHANNEL_16)

/* ---- 电流/母线电压硬件参数 | Current & Vbus sensing hardware parameters ---- */
#define BOARD_CURRENT_SHUNT_OHM (0.002f)             /* 采样电阻 R_shunt [Ohm] (2mOhm) */
#define BOARD_CURRENT_AMPLIFIER_INPUT_OHM (3.3f)     /* 运放输入电阻 Rin [kOhm ratio] */
#define BOARD_CURRENT_AMPLIFIER_FEEDBACK_OHM (47.0f) /* 运放反馈电阻 Rf [kOhm ratio], G = Rf/Rin */
#define BOARD_CURRENT_SENSE_CALIBRATION_RATIO (1.0f) /* 实测标定修正比 (I_real / I_read) | Calib ratio */

#define BOARD_VBUS_DIVIDER_R1 (20) /* 母线分压上电阻比 (200k:10k -> 20:1) | Upper divider ratio */
#define BOARD_VBUS_DIVIDER_R2 (1)  /* 母线分压下电阻比 | Lower divider ratio */

/* ---- 温度范围与过温阈值 | Temperature limits & OT thresholds ---- */
#define BOARD_NTC_TEMPERATURE_MIN_C (-40) /* NTC 温度下限 [C] | NTC min temp [C] */
#define BOARD_NTC_TEMPERATURE_MAX_C (150) /* NTC 温度上限 [C] | NTC max temp [C] */

/* MCU 内部温度传感器 | MCU internal temp sensor: T = (V25 - V_sense) / Avg_Slope + 25 */
#define BOARD_MCU_TEMPERATURE_SENSOR_VOLTAGE_AT_25C_V (1.45f) /* V25 [V] */
#define BOARD_MCU_TEMPERATURE_SENSOR_SLOPE_MV_PER_C (4.3f)    /* Avg_Slope [mV/C] */
#define BOARD_MCU_TEMPERATURE_SENSOR_REFERENCE_C (25.0f)      /* 基准温度 [C] | Reference temp [C] */

#define BOARD_INVERTER_OVERTEMPERATURE_C (120) /* 逆变器过温阈值 [C] | Inverter OT [C] */
#define BOARD_MCU_OVERTEMPERATURE_C (80)       /* MCU 过温阈值 [C] | MCU OT [C] */

/* ---- PWM 输出控制 | PWM output control (TIMER0 CH0/1/2 + complementary) ---- */
#define BOARD_PWM_OUTPUT_MASK                                                                  \
    (TIMER_CHCTL2_CH0EN | TIMER_CHCTL2_CH0NEN | TIMER_CHCTL2_CH1EN | TIMER_CHCTL2_CH1NEN |     \
     TIMER_CHCTL2_CH2EN | TIMER_CHCTL2_CH2NEN)
#define BOARD_PWM_OUTPUT_ENABLE() (TIMER_CHCTL2(TIMER0) |= BOARD_PWM_OUTPUT_MASK)
#define BOARD_PWM_OUTPUT_DISABLE() (TIMER_CHCTL2(TIMER0) &= ~(BOARD_PWM_OUTPUT_MASK))

#define BOARD_PWM_SET_COMPARE_A(compare_ticks) (TIMER_CH0CV(TIMER0) = (uint32_t)(compare_ticks))
#define BOARD_PWM_SET_COMPARE_B(compare_ticks) (TIMER_CH1CV(TIMER0) = (uint32_t)(compare_ticks))
#define BOARD_PWM_SET_COMPARE_C(compare_ticks) (TIMER_CH2CV(TIMER0) = (uint32_t)(compare_ticks))

/* ---- 板级接口 | Board API ---- */
void zf_evb_l24v1_init(void);                                /* 外设与中断初始化 | Init peripherals & NVIC */
void zf_evb_l24v1_encoder_init(void);                        /* 编码器 SPI0 + 引脚 (含 SPI0 重映射; 关 JTAG 之后调用) | Encoder SPI0 & pins */
int16_t zf_evb_l24v1_ntc_adc_to_temperature(uint16_t adc);   /* NTC 原始码 -> 温度 [0.1 C] | NTC ADC -> 0.1 C */
int16_t zf_evb_l24v1_mcu_adc_to_temperature(uint16_t adc);   /* MCU 温度传感器原始码 -> 温度 [C] | MCU ADC -> C */
void zf_evb_l24v1_timer0_irq_handler(void);                  /* TIMER0 更新中断体 | TIMER0 update ISR body */
void zf_evb_l24v1_write_pwm_compare(void);                   /* 限幅并写入 TIMER0 比较值 | Clamp & write CCR */

#endif /* ZF_EVB_L24V1_H */
