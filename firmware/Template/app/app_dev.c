/**
 * \file app_dev.c
 * \brief 应用层设备实现: 板级初始化 / UART DMA 发送与队列 / 示波器帧 / 硬件刹车
 *        Application device implementation: board init, UART DMA queues, scope logger & hardware break
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#include "app_dev.h"
#include "gd32f30x.h"
#include "motor_ctrl.h"
#include <string.h>

#define APP_SCOPE_JUSTFLOAT_TAIL_BITS (0x7F800000u) /* JustFloat 帧尾 (+Inf, LE: 00 00 80 7F) */

volatile app_uart_t g_app_uart = {0};
volatile app_adc_raw_t g_app_adc_raw = {0};
volatile app_scope_log_t g_app_scope = {0};

void app_dev_init(void)
{
    /* 在开中断之前先写帧尾位模式 (写整型 .buf 避免 float 隐式转换) | Set JustFloat tail before IRQ enable */
    g_app_scope.scope_buf[APP_SCOPE_LOG_BUF_LEN - 1u].buf = APP_SCOPE_JUSTFLOAT_TAIL_BITS;
    zf_evb_l24v1_init();
}

void app_dev_uart_tx_start(void)
{
    uint16_t tx_length;

    if (g_app_uart.is_tx_busy != 0U)
    {
        return;
    }

    /* 先置忙标志再启 DMA, 防止短包完成中断早于置位导致死锁 | Set busy before arming DMA */
    g_app_uart.is_tx_busy = 1U;
    __DMB();

    dma_channel_disable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);
    tx_length = app_fifo_read(&g_app_uart.tx_fifo, (uint8_t *)g_app_uart.tx_dma_buffer,
                              ARRAY_SIZE(g_app_uart.tx_dma_buffer));
    if (tx_length == 0U)
    {
        g_app_uart.is_tx_busy = 0U;
        return;
    }

    __DMB();
    dma_interrupt_flag_clear(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, DMA_INT_FLAG_G);
    dma_transfer_number_config(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH, tx_length);
    dma_channel_enable(BOARD_UART0_DMA, BOARD_UART0_TX_DMA_CH);
}

void app_dev_uart_tx_task(void)
{
    if ((g_app_uart.is_tx_busy == 0U) && (app_fifo_get_used_count(&g_app_uart.tx_fifo) > 0U))
    {
        app_dev_uart_tx_start();
    }
}

uint16_t app_dev_uart_tx_enqueue(const uint8_t *data, uint16_t length)
{
    uint16_t written_length;

    if ((data == NULL) || (length == 0U))
    {
        return 0U;
    }

    written_length = app_fifo_write(&g_app_uart.tx_fifo, data, length);
    if (written_length < length)
    {
        g_app_uart.tx_drop_count += (uint32_t)(length - written_length);
    }
    return written_length;
}

uint16_t app_dev_uart_tx_get_free_count(void)
{
    return app_fifo_get_free_count(&g_app_uart.tx_fifo);
}

uint8_t app_dev_uart_tx_is_busy(void)
{
    return ((g_app_uart.is_tx_busy != 0U) || (app_fifo_get_used_count(&g_app_uart.tx_fifo) > 0U)) ? 1U : 0U;
}

uint16_t app_dev_uart_rx_read(uint8_t *data, uint16_t length)
{
    if ((data == NULL) || (length == 0U))
    {
        return 0U;
    }

    return app_fifo_read(&g_app_uart.rx_fifo, data, length);
}

uint16_t app_dev_uart_rx_get_count(void)
{
    return app_fifo_get_used_count(&g_app_uart.rx_fifo);
}

void app_dev_uart_echo_test(void)
{
    uint8_t buffer[APP_UART_DMA_BUFFER_SIZE];
    uint16_t rx_length;

    if (app_dev_uart_rx_get_count() > 0U)
    {
        rx_length = app_dev_uart_rx_read(buffer, ARRAY_SIZE(buffer));
        if (rx_length > 0U)
        {
            (void)app_dev_uart_tx_enqueue(buffer, rx_length);
        }
    }
}

/* 整帧入队 4 通道 JustFloat (20B): 剩余不足一帧则整帧丢弃, 防止半帧破坏帧同步
 * Atomic 20B JustFloat enqueue: drop whole frame when free < 20B to preserve framing */
void app_dev_scope_log_isr(float ch0, float ch1, float ch2, float ch3)
{
    g_app_scope.scope_buf[0].raw = ch0;
    g_app_scope.scope_buf[1].raw = ch1;
    g_app_scope.scope_buf[2].raw = ch2;
    g_app_scope.scope_buf[3].raw = ch3;

    if (app_fifo_get_free_count(&g_app_uart.tx_fifo) >= (uint16_t)sizeof(g_app_scope))
    {
        (void)app_fifo_write(&g_app_uart.tx_fifo, (const uint8_t *)&g_app_scope, (uint16_t)sizeof(g_app_scope));
    }
    else
    {
        g_app_uart.tx_drop_count += (uint32_t)sizeof(g_app_scope);
    }
}

/* ---- SPSC 环形队列 | Lock-free SPSC ring FIFO ----
 * used = (uint16_t)(tail - head), free = N - used, idx = cursor & (N - 1) */
uint16_t app_fifo_write(volatile app_fifo_t *fifo, const uint8_t *data, uint16_t length)
{
    uint16_t used_count = (uint16_t)(fifo->tail - fifo->head);
    uint16_t free_count;
    uint16_t tail_index;
    uint16_t first_chunk;

    if (used_count > (uint16_t)sizeof(fifo->buffer))
    {
        fifo->head = 0U;
        fifo->tail = 0U;
        used_count = 0U;
    }

    free_count = (uint16_t)(sizeof(fifo->buffer) - used_count);
    if (length > free_count)
    {
        length = free_count;
    }
    if (length == 0U)
    {
        return 0U;
    }

    tail_index = fifo->tail & (APP_UART_FIFO_SIZE - 1u);
    first_chunk = (uint16_t)(sizeof(fifo->buffer) - tail_index);
    if (length <= first_chunk)
    {
        memcpy((uint8_t *)fifo->buffer + tail_index, data, length);
    }
    else
    {
        memcpy((uint8_t *)fifo->buffer + tail_index, data, first_chunk);
        memcpy((uint8_t *)fifo->buffer, data + first_chunk, length - first_chunk);
    }
    __DMB();
    fifo->tail += length;
    return length;
}

uint16_t app_fifo_read(volatile app_fifo_t *fifo, uint8_t *data, uint16_t length)
{
    uint16_t used_count = (uint16_t)(fifo->tail - fifo->head);
    uint16_t head_index;
    uint16_t first_chunk;

    if (used_count > (uint16_t)sizeof(fifo->buffer))
    {
        fifo->head = 0U;
        fifo->tail = 0U;
        return 0U;
    }
    if (length > used_count)
    {
        length = used_count;
    }
    if (length == 0U)
    {
        return 0U;
    }

    head_index = fifo->head & (APP_UART_FIFO_SIZE - 1u);
    first_chunk = (uint16_t)(sizeof(fifo->buffer) - head_index);
    if (length <= first_chunk)
    {
        memcpy(data, (uint8_t *)fifo->buffer + head_index, length);
    }
    else
    {
        memcpy(data, (uint8_t *)fifo->buffer + head_index, first_chunk);
        memcpy(data + first_chunk, (uint8_t *)fifo->buffer, length - first_chunk);
    }
    __DMB();
    fifo->head += length;
    return length;
}

uint16_t app_fifo_get_used_count(volatile app_fifo_t *fifo)
{
    uint16_t used_count = (uint16_t)(fifo->tail - fifo->head);
    return (used_count > (uint16_t)sizeof(fifo->buffer)) ? (uint16_t)0 : used_count;
}

uint16_t app_fifo_get_free_count(volatile app_fifo_t *fifo)
{
    return (uint16_t)((uint16_t)sizeof(fifo->buffer) - app_fifo_get_used_count(fifo));
}

void app_fifo_clear(volatile app_fifo_t *fifo)
{
    fifo->head = fifo->tail;
    __DMB();
}

void app_dev_break_handler(void)
{
    /* 立即关断六路 PWM 并锁存过流, 防止 OUTAUTO 刹车撤除后恢复输出 | Disable PWM & latch OC */
    BOARD_PWM_OUTPUT_DISABLE();
    motor_ctrl_trip_fault(MOTOR_CTRL_FAULT_OVERCURRENT);
}
