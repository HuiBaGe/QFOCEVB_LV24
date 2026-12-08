/**
 * \file gd32f30x_it.c
 * \brief 中断服务函数分发: 内核异常 / TIMER0 更新与刹车 / USART0 空闲 / DMA0 收发
 *        Interrupt service dispatchers: core faults, TIMER0 UP/BRK, USART0 IDLE & DMA0 TX/RX
 * \layer 应用层中断入口 (向量名由启动文件固定) | Application IRQ vectors (startup-fixed names)
 */
#include "gd32f30x.h"
#include "gd32f30x_it.h"
#include "main.h"
#include "systick.h"
#include "app_dev.h"

/* 内核异常立即关断六路 PWM 并等待看门狗复位 | Core fault: disable PWM immediately & wait for WDG */
static inline void cpu_fault_disable_pwm(void)
{
    BOARD_PWM_OUTPUT_DISABLE();
}

void NMI_Handler(void) {}

void HardFault_Handler(void)
{
    cpu_fault_disable_pwm();
    while (1) {}
}

void MemManage_Handler(void)
{
    cpu_fault_disable_pwm();
    while (1) {}
}

void BusFault_Handler(void)
{
    cpu_fault_disable_pwm();
    while (1) {}
}

void UsageFault_Handler(void)
{
    cpu_fault_disable_pwm();
    while (1) {}
}

void SVC_Handler(void) {}
void DebugMon_Handler(void) {}
void PendSV_Handler(void) {}

void SysTick_Handler(void)
{
    delay_decrement();
}

/* ---- TIMER0 中断 (UP / BRK / TRG_CMT 独立向量) | TIMER0 IRQs ---- */
void TIMER0_UP_IRQHandler(void)
{
    if ((TIMER_INTF(TIMER0) & TIMER_INT_FLAG_UP) != 0U)
    {
        /* 首动作触发 ADC, 转换期间清标志并进快环 | Trigger ADC first, clear UP flag, run fast loop */
        ADC_CTL1(ADC0) |= ADC_CTL1_SWRCST;
        TIMER_INTF(TIMER0) = (~(uint32_t)(TIMER_INT_FLAG_UP));
        zf_evb_l24v1_timer0_irq_handler();
    }
}

void TIMER0_BRK_IRQHandler(void)
{
    if ((TIMER_INTF(TIMER0) & TIMER_INT_FLAG_BRK) != 0U)
    {
        app_dev_break_handler();
        timer_interrupt_flag_clear(TIMER0, TIMER_INT_FLAG_BRK);
    }
}

void TIMER0_TRG_CMT_IRQHandler(void)
{
    if ((TIMER_INTF(TIMER0) & TIMER_INT_FLAG_CMT) != 0U)
    {
        timer_interrupt_flag_clear(TIMER0, TIMER_INT_FLAG_CMT);
    }
}

/* ---- USART0 + DMA0 (TX = CH3, RX = CH4) ---- */

/* RX DMA 数据入队并重装: rx_len = buf_size - remaining | Commit RX DMA bytes to rx_fifo & re-arm */
static inline void uart0_rx_dma_commit_and_rearm(uint16_t remaining_count)
{
    uint16_t rx_length;
    uint16_t written_length;

    if (remaining_count > sizeof(g_app_uart.rx_dma_buffer))
    {
        remaining_count = 0U;
    }
    rx_length = (uint16_t)(sizeof(g_app_uart.rx_dma_buffer) - remaining_count);
    if (rx_length > 0U)
    {
        written_length = app_fifo_write(&g_app_uart.rx_fifo, (const uint8_t *)g_app_uart.rx_dma_buffer, rx_length);
        if (written_length < rx_length)
        {
            g_app_uart.rx_drop_count += (uint32_t)(rx_length - written_length);
        }
    }

    dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, DMA_INT_FLAG_G);
    dma_transfer_number_config(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, sizeof(g_app_uart.rx_dma_buffer));
    dma_channel_enable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
}

/* USART0 空闲中断: 停 RX DMA -> 读 STAT0+DATA 清 IDLEF -> 入队并重装 | USART0 IDLE IRQ */
void USART0_IRQHandler(void)
{
    if (RESET != usart_interrupt_flag_get(USART0, USART_INT_FLAG_IDLE))
    {
        uint16_t remaining_count;
        volatile uint32_t clear_sequence;

        dma_channel_disable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
        remaining_count = dma_transfer_number_get(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);

        /* GD32F30x 清 IDLEF 须先读 STAT0 再读 DATA (防中断风暴) | Clear IDLEF via STAT0+DATA read */
        clear_sequence = USART_STAT0(USART0);
        clear_sequence = USART_DATA(USART0);
        (void)clear_sequence;

        uart0_rx_dma_commit_and_rearm(remaining_count);
    }
}

/* USART0 TX DMA 完成中断: 队列非空则无缝续传, 否则清忙标志 | USART0 TX DMA complete IRQ */
void DMA0_Channel3_IRQHandler(void)
{
    if (RESET != dma_interrupt_flag_get(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, DMA_INT_FLAG_FTF))
    {
        dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, DMA_INT_FLAG_G);
        dma_channel_disable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);

        if (app_fifo_get_used_count(&g_app_uart.tx_fifo) > 0U)
        {
            uint16_t tx_length = app_fifo_read(&g_app_uart.tx_fifo, (uint8_t *)g_app_uart.tx_dma_buffer,
                                               ARRAY_SIZE(g_app_uart.tx_dma_buffer));
            if (tx_length == 0U)
            {
                g_app_uart.is_tx_busy = 0U;
            }
            else
            {
                __DMB();
                dma_transfer_number_config(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, tx_length);
                dma_channel_enable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);
            }
        }
        else
        {
            g_app_uart.is_tx_busy = 0U;
        }
    }
}

/* USART0 RX DMA 满中断: 连续接收无空闲时入队并重装 | USART0 RX DMA full IRQ */
void DMA0_Channel4_IRQHandler(void)
{
    if (RESET != dma_interrupt_flag_get(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, DMA_INT_FLAG_FTF))
    {
        uint16_t remaining_count;

        dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH, DMA_INT_FLAG_G);
        dma_channel_disable(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
        remaining_count = dma_transfer_number_get(BOARD_UART0_DMA, BOARD_UART0_RX_DMA_CH);
        uart0_rx_dma_commit_and_rearm(remaining_count);
    }
}
