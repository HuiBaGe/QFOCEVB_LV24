/**
 * \file app_dev.h
 * \brief 应用层设备接口: 板级入口 / ADC 原始缓冲 / UART DMA 队列 / 示波器日志帧
 *        Application device layer: board entry, ADC raw buffer, UART DMA FIFOs & scope frame
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 串口收发路径 | UART data paths:
 *   RX: USART0 -> DMA0_CH4 -> rx_dma_buffer[32] --(IDLE/FTF ISR)--> rx_fifo[256] -> app_dev_uart_rx_read()
 *   TX: enqueue -> tx_fifo[256] --(tx_task / DMA0_CH3 FTF ISR)--> tx_dma_buffer[32] -> USART0
 *
 * 无锁 SPSC 环形队列 | Lock-free SPSC ring FIFO (size = 2^n):
 *   used  = (uint16_t)(tail - head),  free = N - used,  idx = cursor & (N - 1)
 */
#ifndef APP_DEV_H
#define APP_DEV_H

#include <stdint.h>
#include "gd32f30x.h"
#include "ZF_EVB_L24V1.h"

#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))

/* ---- 板级与硬件刹车 | Board init & hardware break ---- */
void app_dev_init(void);          /* 初始化示波器帧尾与板级外设 (开启电流环中断) | Init scope tail & board */
void app_dev_break_handler(void); /* TIMER0 BKIN 刹车处理: 关 PWM 并锁存过流 | Break ISR: PWM off & latch OC */
extern volatile uint16_t g_app_break_count;       /* 刹车中断次数 | Break ISR count (diagnostics) */
extern volatile uint16_t g_app_break_fault_count; /* 其中锁存为过流的次数 | Breaks latched as OC */
extern volatile uint32_t g_app_break_tick;        /* 最近一次刹车时的 PWM 周期计数 | Tick of the last break */
extern volatile uint32_t g_app_reset_flags;       /* 本次复位的原因 (RCU_RSTSCK_xxx 位图) | Reset cause of this boot */

/* ---- ADC 规则组原始缓冲 (DMA0_CH0 循环写入) | ADC raw DMA buffer ---- */
#define APP_ADC_RAW_CHANNEL_COUNT (10u)

typedef struct
{
    volatile int16_t data[APP_ADC_RAW_CHANNEL_COUNT]; /* 下标见 board_adc_index_t | Indexed by board_adc_index_t */
} app_adc_raw_t;

extern volatile app_adc_raw_t g_app_adc_raw;

#define APP_DEV_GET_ADC_RAW(index) (g_app_adc_raw.data[(index)])

/* ---- UART DMA 环形队列 | UART DMA ring queues ---- */
#define APP_UART_FIFO_SIZE (256u)      /* 队列容量 [B] (必须为 2 的幂) | FIFO capacity [B] (power of 2) */
#define APP_UART_DMA_BUFFER_SIZE (32u) /* 单次 DMA 缓冲 [B] | Single DMA transfer buffer [B] */

_Static_assert((APP_UART_FIFO_SIZE & (APP_UART_FIFO_SIZE - 1u)) == 0u, "APP_UART_FIFO_SIZE must be a power of 2");

typedef struct
{
    volatile uint8_t buffer[APP_UART_FIFO_SIZE];
    volatile uint16_t head; /* 消费者单调下标 | Consumer cursor (monotonic) */
    volatile uint16_t tail; /* 生产者单调下标 | Producer cursor (monotonic) */
} app_fifo_t;

typedef struct
{
    app_fifo_t rx_fifo;                                       /* RX 队列 (ISR 写, 主循环读) | RX ring FIFO */
    app_fifo_t tx_fifo;                                       /* TX 队列 (上层写, 任务/ISR 读) | TX ring FIFO */
    volatile uint8_t rx_dma_buffer[APP_UART_DMA_BUFFER_SIZE]; /* RX DMA 缓冲 | RX DMA buffer */
    volatile uint8_t tx_dma_buffer[APP_UART_DMA_BUFFER_SIZE]; /* TX DMA 缓冲 | TX DMA buffer */
    volatile uint8_t is_tx_busy;                              /* 1 = TX DMA 忙; 0 = 空闲 | TX DMA busy flag */
    volatile uint32_t rx_drop_count;                          /* RX 队满丢弃字节累计 | RX dropped bytes */
    volatile uint32_t tx_drop_count;                          /* TX 队满丢弃字节累计 | TX dropped bytes */
} app_uart_t;

/* ---- JustFloat 4 通道示波器帧 (4 * float + 0x7F800000 帧尾 = 20B) | JustFloat 4-ch frame ---- */
#define APP_SCOPE_LOG_BUF_LEN (5u)

typedef union app_scope_log_unit
{
    float raw;
    uint32_t buf;
} app_scope_log_unit_t;

typedef struct app_scope_log
{
    app_scope_log_unit_t scope_buf[APP_SCOPE_LOG_BUF_LEN];
} app_scope_log_t;

extern volatile app_uart_t g_app_uart;
extern volatile app_scope_log_t g_app_scope;

/* ---- 串口队列接口与 TX 任务 | UART queue API & TX task ---- */
void app_dev_uart_tx_task(void);                                      /* 主循环发送任务 | Main-loop TX pump */
void app_dev_uart_tx_start(void);                                     /* 空闲时触发单次 TX DMA | Kick TX DMA if idle */
uint16_t app_dev_uart_tx_enqueue(const uint8_t *data, uint16_t len);  /* 入队待发字节 | Enqueue TX bytes */
uint16_t app_dev_uart_tx_get_free_count(void);                        /* 查询 TX 剩余空间 | TX free bytes */
uint8_t app_dev_uart_tx_is_busy(void);                                /* 1 = DMA 忙或队列非空 | TX active flag */
uint16_t app_dev_uart_rx_read(uint8_t *data, uint16_t len);           /* 读出接收字节 | Read RX bytes */
uint16_t app_dev_uart_rx_get_count(void);                             /* 查询 RX 待读字节 | RX available bytes */
void app_dev_uart_echo_test(void);                                    /* 回环联调辅助 | RX->TX loopback helper */
void app_dev_scope_log_isr(float ch0, float ch1, float ch2, float ch3); /* ISR 整帧发送 4 通道波形 | Log 4-ch scope frame */

/* ---- 底层环形队列原语 | Low-level FIFO primitives ---- */
uint16_t app_fifo_write(volatile app_fifo_t *fifo, const uint8_t *data, uint16_t length);
uint16_t app_fifo_read(volatile app_fifo_t *fifo, uint8_t *data, uint16_t length);
uint16_t app_fifo_get_used_count(volatile app_fifo_t *fifo);
uint16_t app_fifo_get_free_count(volatile app_fifo_t *fifo);
void app_fifo_clear(volatile app_fifo_t *fifo);

#endif /* APP_DEV_H */
