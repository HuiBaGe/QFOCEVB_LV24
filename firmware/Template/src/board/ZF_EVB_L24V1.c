/**
 * \file ZF_EVB_L24V1.c
 * \brief ZF_EVB_L24V1 板级外设初始化、TIMER0 电流环中断处理与温度换算
 *        ZF_EVB_L24V1 board peripheral init, TIMER0 fast-loop handler & temperature conversion
 * \layer 板级层 (src/board/) | Board Layer (src/board/)
 *
 * 采样与发波时序 | Fast-loop timing (20kHz center-aligned PWM, peak update IRQ):
 *   TIMER0_UP -> SW-trigger ADC -> 读编码器一帧 (与 ADC 转换并行) -> latch raw ADC -> app_execute_adc_isr() -> write shadow CCR
 * DMA 通道 | DMA mapping: ADC0 = DMA0_CH0 (circular), USART0_TX = DMA0_CH3, USART0_RX = DMA0_CH4
 */
#include "app_dev.h"
#include "ZF_EVB_L24V1.h"
#include "gd32f30x.h"
#include "ntc_10k_3380.h"
#include "adcMeas.h"
#include "systick.h"
#include "app.h"
#include "motorCtrlPwm.h"
#include "motor_ctrl.h"
#include "defines.h"
#include "systime.h"
#include "kth5502.h"

#define BOARD_TIMER_VALLEY_WINDOW_TICKS (2u * (TIMER_CLOCK_HZ / 1000000u)) /* 谷值判定窗口 2us [ticks] | Valley window */
#define BOARD_ADC_WAIT_COUNTER_TICKS (6u * (TIMER_CLOCK_HZ / 1000000u))    /* ADC 等待 6us [ticks] | ADC wait (> 5.07us) */
#define BOARD_ADC_WAIT_TIMEOUT_LOOPS (20000u)                              /* 等待防死循环上限 | Wait timeout loops */
#define BOARD_ADC_OFFSET_SAMPLE_COUNT (10u)                                /* 零偏标定采样次数 | Offset avg count */
#define BOARD_UART_BAUDRATE (4000000)                                      /* USART0 波特率 [bps] | UART baudrate */

static void zf_evb_l24v1_gpio_init(void)
{
    /* LED (PC13, <= 2MHz) & DEBUG IO (PA11/PA12) */
    gpio_init(BOARD_LED_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_2MHZ, BOARD_LED_PIN);
    gpio_init(BOARD_DEBUG_IO1_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, BOARD_DEBUG_IO1_PIN);
#if BOARD_DEBUG_IO2_ENABLE
    gpio_init(BOARD_DEBUG_IO2_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, BOARD_DEBUG_IO2_PIN);
#endif

    /* UART0 (PB6/PB7 remap) + 编码器 SPI0 重映射 (PA15/PB3/PB4), 再保留 SWD 释放 JTAG
     * (JTAG 引脚要等 SWJ_CFG 写过之后才能当 GPIO / AF 用, 所以编码器引脚在关 JTAG 之后再初始化)
     * | Remap UART0 & SPI0, then SWD-only (JTAG pins become usable only after SWJ_CFG) */
    gpio_pin_remap_config(GPIO_USART0_REMAP, ENABLE);
    gpio_pin_remap_config(GPIO_SPI0_REMAP, ENABLE);
    gpio_pin_remap_config(GPIO_SWJ_SWDPENABLE_REMAP, ENABLE);
    gpio_init(BOARD_UART0_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_UART0_TX_PIN);
    gpio_init(BOARD_UART0_PORT, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, BOARD_UART0_RX_PIN);
    zf_evb_l24v1_encoder_init();

    /* PWM 6 路互补输出 (TIMER0 CH0/1/2 & CH0N/1N/2N) | 6-ch complementary PWM */
    gpio_init(BOARD_PWM_HIGH_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_A_HIGH_PIN);
    gpio_init(BOARD_PWM_HIGH_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_B_HIGH_PIN);
    gpio_init(BOARD_PWM_HIGH_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_C_HIGH_PIN);
    gpio_init(BOARD_PWM_LOW_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_A_LOW_PIN);
    gpio_init(BOARD_PWM_LOW_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_B_LOW_PIN);
    gpio_init(BOARD_PWM_LOW_SIDE_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_PWM_PHASE_C_LOW_PIN);

#if BOARD_BRAKE_INPUT_ENABLE
    /* 刹车输入 PB12: 输入下拉 + 高有效 (悬空为低不误触发) | BKIN: pull-down, active-high */
    gpio_init(BOARD_BRAKE_INPUT_PORT, GPIO_MODE_IPD, GPIO_OSPEED_50MHZ, BOARD_BRAKE_INPUT_PIN);
#endif

    /* ADC 模拟输入 | ADC analog inputs */
    gpio_init(BOARD_ADC_IA_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_IA_PIN);
    gpio_init(BOARD_ADC_IB_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_IB_PIN);
    gpio_init(BOARD_ADC_IBUS_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_IBUS_PIN);
    gpio_init(BOARD_ADC_OC_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_OC_PIN);
    gpio_init(BOARD_ADC_VA_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_VA_PIN);
    gpio_init(BOARD_ADC_VB_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_VB_PIN);
    gpio_init(BOARD_ADC_VC_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_VC_PIN);
    gpio_init(BOARD_ADC_NTC_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_NTC_PIN);
    gpio_init(BOARD_ADC_SPEED_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_SPEED_PIN);
    gpio_init(BOARD_ADC_VSUP_PORT, GPIO_MODE_AIN, GPIO_OSPEED_50MHZ, BOARD_ADC_VSUP_PIN);

    BOARD_DEBUG_IO1_OFF();
#if BOARD_DEBUG_IO2_ENABLE
    BOARD_DEBUG_IO2_OFF();
#endif
}

static void zf_evb_l24v1_uart0_init(void)
{
    rcu_periph_clock_enable(RCU_USART0);
    usart_deinit(USART0);
    usart_word_length_set(USART0, USART_WL_8BIT);
    usart_stop_bit_set(USART0, USART_STB_1BIT);
    usart_parity_config(USART0, USART_PM_NONE);
    usart_baudrate_set(USART0, BOARD_UART_BAUDRATE);
    usart_receive_config(USART0, USART_RECEIVE_ENABLE);
    usart_transmit_config(USART0, USART_TRANSMIT_ENABLE);
    usart_enable(USART0);
}

static void zf_evb_l24v1_uart0_rx_dma_init(void)
{
    dma_parameter_struct dma_config;

    rcu_periph_clock_enable(RCU_DMA0);

    dma_deinit(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
    dma_struct_para_init(&dma_config);
    dma_config.direction = DMA_PERIPHERAL_TO_MEMORY;
    dma_config.memory_addr = (uint32_t)&(g_app_uart.rx_dma_buffer);
    dma_config.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_config.memory_width = DMA_MEMORY_WIDTH_8BIT;
    dma_config.number = sizeof(g_app_uart.rx_dma_buffer);
    dma_config.periph_addr = (uint32_t)&USART_DATA(USART0);
    dma_config.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_config.periph_width = DMA_PERIPHERAL_WIDTH_8BIT;
    dma_config.priority = DMA_PRIORITY_LOW;
    dma_init(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, &dma_config);

    /* 单次模式: IDLE 或满中断重装 | Normal mode: re-armed on IDLE / FTF IRQ */
    dma_circulation_disable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
    dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, DMA_INT_FLAG_G);
    dma_interrupt_enable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, DMA_INT_FTF);
    dma_channel_enable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
}

static void zf_evb_l24v1_uart0_tx_dma_init(void)
{
    dma_parameter_struct dma_config;

    rcu_periph_clock_enable(RCU_DMA0);

    dma_deinit(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);
    dma_struct_para_init(&dma_config);
    dma_config.direction = DMA_MEMORY_TO_PERIPHERAL;
    dma_config.memory_addr = (uint32_t)(&g_app_uart.tx_dma_buffer);
    dma_config.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_config.memory_width = DMA_MEMORY_WIDTH_8BIT;
    dma_config.number = sizeof(g_app_uart.tx_dma_buffer);
    dma_config.periph_addr = (uint32_t)&USART_DATA(USART0);
    dma_config.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_config.periph_width = DMA_PERIPHERAL_WIDTH_8BIT;
    dma_config.priority = DMA_PRIORITY_LOW;
    dma_init(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, &dma_config);

    /* 单次模式, 暂不使能通道 (由 app_dev_uart_tx_task 按需启动) | Normal mode, armed on demand */
    dma_circulation_disable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);
    usart_dma_transmit_config(USART0, USART_TRANSMIT_DMA_ENABLE);
    dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, DMA_INT_FLAG_G);
    dma_interrupt_enable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, DMA_INT_FTF);
}

static void zf_evb_l24v1_uart_init(void)
{
    volatile uint32_t clear_sequence;

    zf_evb_l24v1_uart0_init();
    zf_evb_l24v1_uart0_tx_dma_init();
    zf_evb_l24v1_uart0_rx_dma_init();
    usart_dma_receive_config(USART0, USART_RECEIVE_DMA_ENABLE);
    usart_dma_transmit_config(USART0, USART_TRANSMIT_DMA_ENABLE);
    for (uint16_t poll_count = 0U; poll_count < 1000U; poll_count++)
    {
        if (RESET != usart_flag_get(USART0, USART_FLAG_IDLE))
        {
            break;
        }
    }
    /* GD32F30x 清 IDLEF 须先读 STAT0 再读 DATA | Clear IDLEF by reading STAT0 then DATA */
    clear_sequence = USART_STAT0(USART0);
    clear_sequence = USART_DATA(USART0);
    (void)clear_sequence;
    usart_interrupt_enable(USART0, USART_INT_IDLE);
}

/* 编码器 SPI0 与三根信号线 | Encoder SPI0 and its three lines (called with JTAG already disabled)
 *   NSS/PA15  GPIO 推挽输出, 空闲高 (SPI 用软件 NSS 模式, PA15 不归外设管)
 *   SCK/PB3   平时 AF 推挽 (Mode 3 空闲高); 命令字节那一小段时间由总线层切成 GPIO 输出
 *   DATA/PB4  平时上拉输入 (芯片回数据); 命令字节期间由总线层切成 GPIO 输出 */
void zf_evb_l24v1_encoder_init(void)
{
    spi_parameter_struct spi_config;

    rcu_periph_clock_enable(RCU_SPI0);
    spi_i2s_deinit(BOARD_ENC_SPI);

    /* 先写好输出锁存再切输出, 避免上电毛刺: NSS / SCK 空闲为高 | Preload latches: NSS & SCK idle high */
    BOARD_ENC_CSN_HIGH();
    gpio_init(BOARD_ENC_CSN_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_50MHZ, BOARD_ENC_CSN_PIN);
    GPIO_BOP(BOARD_ENC_SCK_PORT) = BOARD_ENC_SCK_PIN;
    gpio_init(BOARD_ENC_SCK_PORT, GPIO_MODE_AF_PP, GPIO_OSPEED_50MHZ, BOARD_ENC_SCK_PIN);
    gpio_init(BOARD_ENC_DATA_PORT, GPIO_MODE_IPU, GPIO_OSPEED_50MHZ, BOARD_ENC_DATA_PIN);

    /* 主机全双工 + 软件 NSS (SWNSSEN = 1, SWNSS = 1), Mode 3 (CKPL = 1, CKPH = 1), 8 位, MSB 先发
     * 全双工模式下硬件只在发送缓冲非空时出时钟: 写一个字节才收一个字节, 帧与帧之间时钟自然停住。
     * MOSI (PB5) 没有接线, 发出去的哑元无影响 | Master, software NSS, mode 3 */
    spi_struct_para_init(&spi_config);
    spi_config.device_mode = SPI_MASTER;
    spi_config.trans_mode = SPI_TRANSMODE_FULLDUPLEX;
    spi_config.frame_size = SPI_FRAMESIZE_8BIT;
    spi_config.nss = SPI_NSS_SOFT;
    spi_config.endian = SPI_ENDIAN_MSB;
    spi_config.clock_polarity_phase = SPI_CK_PL_HIGH_PH_2EDGE;
    spi_config.prescale = BOARD_ENC_SPI_PRESCALE;
    spi_init(BOARD_ENC_SPI, &spi_config);
    spi_enable(BOARD_ENC_SPI);
}

static void zf_evb_l24v1_timer0_init(void)
{
    timer_oc_parameter_struct oc_config;
    timer_parameter_struct timer_config;
    timer_break_parameter_struct break_config;

    rcu_periph_clock_enable(RCU_TIMER0);
    timer_deinit(TIMER0);

    /* 中心对齐 PWM | Center-aligned PWM: period = f_timer / (2 * f_pwm) - 1 = 2999 */
    timer_config.prescaler = 0;
    timer_config.alignedmode = TIMER_COUNTER_CENTER_BOTH;
    timer_config.counterdirection = TIMER_COUNTER_CENTER_UP;
    timer_config.period = PWM_PERIOD_TICKS - 1u;
    timer_config.clockdivision = TIMER_CKDIV_DIV1;
    timer_config.repetitioncounter = 0;
    timer_init(TIMER0, &timer_config);

    oc_config.outputstate = TIMER_CCX_ENABLE;
    oc_config.outputnstate = TIMER_CCXN_ENABLE;
    oc_config.ocpolarity = TIMER_OC_POLARITY_HIGH;
    oc_config.ocnpolarity = TIMER_OCN_POLARITY_HIGH;
    oc_config.ocidlestate = TIMER_OC_IDLE_STATE_LOW;
    oc_config.ocnidlestate = TIMER_OCN_IDLE_STATE_LOW;

    timer_channel_output_config(TIMER0, TIMER_CH_0, &oc_config);
    timer_channel_output_config(TIMER0, TIMER_CH_1, &oc_config);
    timer_channel_output_config(TIMER0, TIMER_CH_2, &oc_config);

    timer_channel_output_pulse_value_config(TIMER0, TIMER_CH_0, 0);
    timer_channel_output_mode_config(TIMER0, TIMER_CH_0, TIMER_OC_MODE_PWM0);
    timer_channel_output_shadow_config(TIMER0, TIMER_CH_0, TIMER_OC_SHADOW_ENABLE);

    timer_channel_output_pulse_value_config(TIMER0, TIMER_CH_1, 0);
    timer_channel_output_mode_config(TIMER0, TIMER_CH_1, TIMER_OC_MODE_PWM0);
    timer_channel_output_shadow_config(TIMER0, TIMER_CH_1, TIMER_OC_SHADOW_ENABLE);

    timer_channel_output_pulse_value_config(TIMER0, TIMER_CH_2, 0);
    timer_channel_output_mode_config(TIMER0, TIMER_CH_2, TIMER_OC_MODE_PWM0);
    timer_channel_output_shadow_config(TIMER0, TIMER_CH_2, TIMER_OC_SHADOW_ENABLE);

    /* CH3 不用 (永不匹配) | CH3 unused */
    timer_channel_output_pulse_value_config(TIMER0, TIMER_CH_3, PWM_PERIOD_TICKS * 2u);
    timer_channel_output_mode_config(TIMER0, TIMER_CH_3, TIMER_OC_MODE_TIMING);

    /* 死区与高有效硬件刹车 | Dead-time (300ns) & active-high hardware break */
    break_config.runoffstate = TIMER_ROS_STATE_ENABLE;
    break_config.ideloffstate = TIMER_IOS_STATE_ENABLE;
    break_config.deadtime = PWM_DEADTIME_TICKS;
    break_config.breakpolarity = TIMER_BREAK_POLARITY_HIGH;
    break_config.outputautostate = TIMER_OUTAUTO_ENABLE;
    break_config.protectmode = TIMER_CCHP_PROT_1;
    break_config.breakstate = TIMER_BREAK_ENABLE;
    timer_break_config(TIMER0, &break_config);

    timer_primary_output_config(TIMER0, ENABLE);
    timer_interrupt_enable(TIMER0, TIMER_INT_UP);
#if BOARD_BRAKE_INPUT_ENABLE
    /* 刹车中断不在这里挂: 上电初始化期间刹车输入可能还没稳定 (为高时刹车事件会连续置位, 中断一直重入),
     * 等快环真正打开桥臂输出之前再挂上 (zf_evb_l24v1_timer0_irq_handler)
     * | The break IRQ is armed right before the bridge is enabled, not at init */
#endif
    timer_interrupt_disable(TIMER0, TIMER_INT_CH0);
    timer_interrupt_disable(TIMER0, TIMER_INT_CH1);
    timer_interrupt_disable(TIMER0, TIMER_INT_CH2);
    timer_interrupt_disable(TIMER0, TIMER_INT_CH3);

    BOARD_PWM_OUTPUT_DISABLE();
    timer_auto_reload_shadow_enable(TIMER0);
    timer_enable(TIMER0);
}

/* 等本拍 ADC 转换完成 (30MHz ADC: 前 6 路 1.5c + 第 7 路 Vbus 55.5c = 152 cycles = 5.07us < 6us)
 * Wait for ADC conversion using TIMER0 down-counter (compiler-independent, 6us > 5.07us) */
static inline void zf_evb_l24v1_adc_wait_ready(void)
{
    const uint32_t counter_start = TIMER_CNT(TIMER0);
    uint32_t timeout_count;

    for (timeout_count = 0u; timeout_count < BOARD_ADC_WAIT_TIMEOUT_LOOPS; timeout_count++)
    {
        if ((uint32_t)(counter_start - TIMER_CNT(TIMER0)) >= BOARD_ADC_WAIT_COUNTER_TICKS)
        {
            break;
        }
    }
}

static void zf_evb_l24v1_adc_init(void)
{
    rcu_periph_clock_enable(RCU_ADC0);
    rcu_adc_clock_config(RCU_CKADC_CKAPB2_DIV4); /* f_adc = APB2 / 4 = 30MHz */

    adc_disable(ADC0);
    adc_special_function_config(ADC0, ADC_SCAN_MODE, ENABLE);
    adc_external_trigger_source_config(ADC0, ADC_REGULAR_CHANNEL, ADC0_1_2_EXTTRIG_REGULAR_NONE);
    adc_data_alignment_config(ADC0, ADC_DATAALIGN_RIGHT);
    adc_channel_length_config(ADC0, ADC_REGULAR_CHANNEL, APP_ADC_RAW_CHANNEL_COUNT);

    /* 扫描顺序与 board_adc_index_t 对齐 (相电流最短采样时间排最前) | Scan order = board_adc_index_t */
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_IA, BOARD_ADC_CH_IA, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_IB, BOARD_ADC_CH_IB, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_IBUS, BOARD_ADC_CH_IBUS, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_VA, BOARD_ADC_CH_VA, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_VB, BOARD_ADC_CH_VB, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_VC, BOARD_ADC_CH_VC, ADC_SAMPLETIME_1POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_VSUP, BOARD_ADC_CH_VSUP, ADC_SAMPLETIME_55POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_SPEED, BOARD_ADC_CH_SPEED, ADC_SAMPLETIME_55POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_NTC, BOARD_ADC_CH_NTC, ADC_SAMPLETIME_55POINT5);
    adc_regular_channel_config(ADC0, BOARD_ADC_INDEX_MCU_TEMPERATURE, BOARD_ADC_CH_MCU_TEMPERATURE, ADC_SAMPLETIME_239POINT5);

    adc_tempsensor_vrefint_enable();
    adc_external_trigger_config(ADC0, ADC_REGULAR_CHANNEL, ENABLE);

    adc_enable(ADC0);
    delay_1ms(1);
    adc_calibration_enable(ADC0);

    adc_dma_mode_enable(ADC0);
    adc_interrupt_enable(ADC0, ADC_INT_EOC);
}

/* 上电零偏标定 (桥臂关闭, 取 N 次平均) | Zero-current ADC offset calibration (avg of N samples) */
static void zf_evb_l24v1_adc_calibrate_offset(void)
{
    uint32_t ch0_sum = 0U;
    uint32_t ch1_sum = 0U;
    uint32_t va_sum = 0U;
    uint32_t vb_sum = 0U;
    uint32_t vc_sum = 0U;

    for (volatile uint8_t i = 0U; i < BOARD_ADC_OFFSET_SAMPLE_COUNT; i++)
    {
        ADC_CTL1(ADC0) |= ADC_CTL1_SWRCST;
        BOARD_DEBUG_IO1_ON();
        delay_1ms(1);
        BOARD_DEBUG_IO1_OFF();

        ch0_sum += g_app_adc_raw.data[BOARD_ADC_INDEX_IA];
        ch1_sum += g_app_adc_raw.data[BOARD_ADC_INDEX_IB];
        va_sum += g_app_adc_raw.data[BOARD_ADC_INDEX_VA];
        vb_sum += g_app_adc_raw.data[BOARD_ADC_INDEX_VB];
        vc_sum += g_app_adc_raw.data[BOARD_ADC_INDEX_VC];
    }

    g_adc_meas.current_channel0_offset_adc = ch0_sum / BOARD_ADC_OFFSET_SAMPLE_COUNT;
    g_adc_meas.current_channel1_offset_adc = ch1_sum / BOARD_ADC_OFFSET_SAMPLE_COUNT;
    g_adc_meas.phase_voltage_a_offset_adc = va_sum / BOARD_ADC_OFFSET_SAMPLE_COUNT;
    g_adc_meas.phase_voltage_b_offset_adc = vb_sum / BOARD_ADC_OFFSET_SAMPLE_COUNT;
    g_adc_meas.phase_voltage_c_offset_adc = vc_sum / BOARD_ADC_OFFSET_SAMPLE_COUNT;
}

static void zf_evb_l24v1_adc_dma_init(void)
{
    dma_parameter_struct dma_config;

    rcu_periph_clock_enable(RCU_DMA0);
    dma_deinit(DMA0, DMA_CH0);

    dma_config.periph_addr = (uint32_t)(&ADC_RDATA(ADC0));
    dma_config.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_config.memory_addr = (uint32_t)(&g_app_adc_raw.data);
    dma_config.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_config.periph_width = DMA_PERIPHERAL_WIDTH_16BIT;
    dma_config.memory_width = DMA_MEMORY_WIDTH_16BIT;
    dma_config.direction = DMA_PERIPHERAL_TO_MEMORY;
    dma_config.number = APP_ADC_RAW_CHANNEL_COUNT;
    dma_config.priority = DMA_PRIORITY_HIGH;
    dma_init(DMA0, DMA_CH0, &dma_config);

    dma_circulation_enable(DMA0, DMA_CH0);
    dma_channel_enable(DMA0, DMA_CH0);
}

static void zf_evb_l24v1_nvic_init(void)
{
    nvic_priority_group_set(NVIC_PRIGROUP_PRE4_SUB0);

    nvic_irq_enable(DMA0_Channel3_IRQn, 4, 0); /* USART0 TX DMA */
    nvic_irq_enable(DMA0_Channel4_IRQn, 4, 0); /* USART0 RX DMA */
    nvic_irq_enable(USART0_IRQn, 4, 0);        /* USART0 IDLE */
    nvic_irq_enable(TIMER0_UP_IRQn, 2, 0);     /* 20kHz 电流环 | Fast FOC loop */
#if BOARD_BRAKE_INPUT_ENABLE
    nvic_irq_enable(TIMER0_BRK_IRQn, 0, 0);    /* 硬件刹车 (最高优先级); 中断使能位在开桥臂输出前才置位 | Hardware break (highest) */
#endif
    __enable_irq();
}

void zf_evb_l24v1_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_GPIOC);
    rcu_periph_clock_enable(RCU_AF);

    zf_evb_l24v1_gpio_init();
    zf_evb_l24v1_adc_dma_init();
    zf_evb_l24v1_adc_init();
    zf_evb_l24v1_adc_calibrate_offset();
    g_adc_meas.ntc_adc_filtered = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_NTC);

    zf_evb_l24v1_timer0_init();
    BOARD_PWM_OUTPUT_DISABLE();
    zf_evb_l24v1_uart_init();
    zf_evb_l24v1_nvic_init();
}

int16_t zf_evb_l24v1_ntc_adc_to_temperature(uint16_t adc)
{
    int16_t temperature_decic = ntc_10k_3380_adc_to_temperature(adc);
    const int16_t max_decic = (int16_t)(BOARD_NTC_TEMPERATURE_MAX_C * 10);
    const int16_t min_decic = (int16_t)(BOARD_NTC_TEMPERATURE_MIN_C * 10);

    if (temperature_decic > max_decic)
    {
        temperature_decic = max_decic;
    }
    if (temperature_decic < min_decic)
    {
        temperature_decic = min_decic;
    }
    return temperature_decic;
}

/* T = (V25 - V_sense) * 1000 / Avg_Slope + T_ref,  V_sense = adc * Vref / 4096 */
int16_t zf_evb_l24v1_mcu_adc_to_temperature(uint16_t adc)
{
    const float sensor_voltage_v = (float)adc * BOARD_ADC_VREF_V / BOARD_ADC_FULL_SCALE_ADC;
    const float temperature_c = (BOARD_MCU_TEMPERATURE_SENSOR_VOLTAGE_AT_25C_V - sensor_voltage_v) * 1000.0f /
                                BOARD_MCU_TEMPERATURE_SENSOR_SLOPE_MV_PER_C + BOARD_MCU_TEMPERATURE_SENSOR_REFERENCE_C;

    return (int16_t)temperature_c;
}

void zf_evb_l24v1_timer0_irq_handler(void)
{
    /* 首拍谷值写入 CREP=1, 此后仅在计数器峰值触发本中断 (1 次/PWM 周期) | Lock IRQ to peak only */
    if (TIMER_CNT(TIMER0) < BOARD_TIMER_VALLEY_WINDOW_TICKS)
    {
        TIMER_CREP(TIMER0) = 1;
    }
    else
    {
        /* 延时打开桥臂: 等首拍占空比写入后再开输出, 复查运行态防止刹车打断后误开
         * 开输出之前先清刹车标志、挂刹车中断: 刹车输入此刻为高的话会立刻进刹车处理 (关输出并报过流),
         * 下面的运行态复查就会不通过。刹车处理之后中断被关掉, 下一次开输出时在这里重新挂上
         * | Delayed bridge enable; the break IRQ is (re)armed right before the outputs go on */
        if (g_motor_ctrl_pwm.enable_delay_count > 0U)
        {
            g_motor_ctrl_pwm.enable_delay_count--;
            if (g_motor_ctrl_pwm.enable_delay_count == 0U)
            {
#if BOARD_BRAKE_INPUT_ENABLE
                timer_interrupt_flag_clear(TIMER0, TIMER_INT_FLAG_BRK);
                timer_interrupt_enable(TIMER0, TIMER_INT_BRK);
#endif
                if (motor_ctrl_is_running() != 0U)
                {
                    BOARD_PWM_OUTPUT_ENABLE();
                }
            }
        }

        systime_increment();

        /* 编码器一帧约 11us, 紧跟 ADC 触发之后: 这段时间 ADC 正在转换 (5.07us), 回来时早已就绪
         * 未就绪 (上电延时 / 芯片配置中) 时 sample 直接返回, 不占总线 | Encoder frame overlaps the ADC conversion */
        kth5502_sample();
        zf_evb_l24v1_adc_wait_ready();
        g_adc_meas.current_channel0_adc = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_IA);
        g_adc_meas.current_channel1_adc = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_IB);
        g_adc_meas.vbus_adc = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_VSUP);
        g_adc_meas.speed_pot_adc = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_SPEED);
        g_adc_meas.mcu_temperature_adc = APP_DEV_GET_ADC_RAW(BOARD_ADC_INDEX_MCU_TEMPERATURE);

        app_execute_adc_isr();
    }
}

void zf_evb_l24v1_write_pwm_compare(void)
{
    /* 限幅到 [compare_min_ticks, compare_max_ticks] 并四舍五入写入影子寄存器 | Clamp, round & write shadow CCR */
    for (uint8_t phase = 0U; phase < 3U; phase++)
    {
        float ticks = g_motor_ctrl_pwm.compare_ticks[phase];

        if (ticks < g_motor_ctrl_pwm.compare_min_ticks)
        {
            ticks = g_motor_ctrl_pwm.compare_min_ticks;
        }
        else if (ticks > g_motor_ctrl_pwm.compare_max_ticks)
        {
            ticks = g_motor_ctrl_pwm.compare_max_ticks;
        }
        g_motor_ctrl_pwm.compare_ticks[phase] = ticks;
        g_motor_ctrl_pwm.compare_value[phase] = (uint32_t)(ticks + 0.5f);
    }

    BOARD_PWM_SET_COMPARE_A(g_motor_ctrl_pwm.compare_value[0]);
    BOARD_PWM_SET_COMPARE_B(g_motor_ctrl_pwm.compare_value[1]);
    BOARD_PWM_SET_COMPARE_C(g_motor_ctrl_pwm.compare_value[2]);
}
