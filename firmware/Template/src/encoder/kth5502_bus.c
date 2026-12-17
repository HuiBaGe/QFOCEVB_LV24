/**
 * \file kth5502_bus.c
 * \brief KTH5502 三线 SPI 帧时序 (GD32F303): 硬件 SPI0 收应答 + 软件发命令字节
 *        KTH5502 3-wire SPI frame timing: hardware SPI0 for the reply, software for the command byte
 *
 * 接线 (板级头文件 BOARD_ENC_xxx 宏) | Wiring:
 *   PA15 (SPI0_NSS) -> KTH5502 SENB (pin 8, 片选, 低有效), 软件 NSS 模式, 当作 GPIO 输出
 *   PB3  (SPI0_SCK) -> KTH5502 SCK  (pin 7, Mode 3 空闲高)
 *   PB4  (SPI0_MISO)-> KTH5502 DATA (pin 6, SDI / SDO 内部共用这一根线)
 *   KTH5502 MODE (pin 2) 高电平才是 I2C/SPI 模式 (手册 6.2, 内置 200K 上拉), 低电平是 AB/PWM 输出。
 *
 * 为什么是 "软件发命令 + 硬件收应答" | Why the command byte is sent in software:
 *   芯片的 DATA 是一根双向线: 主机先在同一根线上发 1 字节命令 (如 0x44 读角度), 芯片再从这根线
 *   回 Status + 数据 + CRC。板上只接了 NSS / SCK / DATA 三根线, DATA 接在 MCU 的 MISO 上, MCU 的
 *   MOSI (PB5) 没有接线, 所以硬件 SPI 发不出命令。命令字节这一段把 PB3 / PB4 切成 GPIO 输出,
 *   按 Mode 3 用软件打 8 个时钟; 最后一位被芯片采样后立刻释放 PB4 (切回输入), PB3 切回 SPI0 的
 *   SCK, 剩下的应答全部由硬件 SPI0 以 3.75 MHz 连续移入 (字节之间不留空隙)。
 *   The chip's DATA line is bidirectional and the MCU's MOSI is not wired, so the 8 command bits
 *   are clocked by software; the hardware SPI0 then shifts in the whole reply.
 *
 * 时序 (手册 9.7, Mode 3: CPOL = 1, CPHA = 1) | Timing:
 *   空闲: SCK = 1, CSN = 1, DATA = 输入
 *   写位: SCK 下降沿 -> 更新 DATA -> 半周期 -> SCK 上升沿 (芯片采样) -> 半周期
 *   读位: SCK 下降沿 (芯片更新 SDO, <= 50 ns) -> 半周期 -> SCK 上升沿 (主机采样)
 *   tc(SPC) >= 200 ns, tsu(CS) >= 5 ns, th(CS) >= 10 ns
 *
 * 半周期用 DWT 周期计数器定时 (不靠 NOP 数): GCC / armclang 不管怎么编排指令, 时序都一样。
 * 位周期 29 个内核时钟 = 242 ns @ 120 MHz | Half periods are timed with DWT->CYCCNT.
 *
 * 整帧关中断 | The whole frame runs with interrupts masked:
 *   应答字节是连续移入的 (发送缓冲一空就补下一个哑元), 芯片不会等 CPU。主循环里做初始化事务时
 *   如果被 20kHz 电流环中断 (约 25us) 打断, SPI 在中断期间照跑, CPU 回来已来不及读, 丢一个字节,
 *   循环最后等一个再也不会来的字节。一帧只有约 11us, 初始化阶段偶尔推迟电流环 11us 无妨。
 *   所有等待都有超时, 坏帧直接丢弃并计数, 不会死等。
 */
#include "gd32f30x.h"
#include "kth5502.h"
#include "ZF_EVB_L24V1.h"

/* ---- 引脚 4 位模式值 (与库 gpio_init 的编码一致): CTL[1:0] << 2 | MD[1:0] ---- */
#define ENC_MODE_OUT_PP ((GPIO_MODE_OUT_PP & 0x0FU) | GPIO_OSPEED_50MHZ) /* 0x03: GPIO 推挽输出 | GPIO push-pull */
#define ENC_MODE_AF_PP ((GPIO_MODE_AF_PP & 0x0FU) | GPIO_OSPEED_50MHZ)   /* 0x0B: 复用推挽 (SPI0_SCK) | AF push-pull */
#define ENC_MODE_IPU (GPIO_MODE_IPU & 0x0FU)                             /* 0x08: 上拉输入 | Pull-up input */

/* 软件命令位的位周期 [内核时钟]: 29 -> 242 ns @ 120 MHz (4.1 MHz), 手册下限 200 ns */
#define ENC_BIT_CYCLES (29U)
/* 最后一位被采样后 DATA 再保持的内核时钟数 (手册 th(SI) >= 15 ns), 然后立刻释放给芯片 */
#define ENC_LAST_BIT_HOLD_CYCLES (3U)
/* 等一个 SPI 标志的上限 [内核时钟]: 12000 = 100us @ 120 MHz (一个字节只要 2.13us) */
#define ENC_FLAG_TIMEOUT_CYCLES (12000U)

#define ENC_SCK_HIGH() (GPIO_BOP(BOARD_ENC_SCK_PORT) = BOARD_ENC_SCK_PIN)
#define ENC_SCK_LOW() (GPIO_BC(BOARD_ENC_SCK_PORT) = BOARD_ENC_SCK_PIN)
#define ENC_DATA_HIGH() (GPIO_BOP(BOARD_ENC_DATA_PORT) = BOARD_ENC_DATA_PIN)
#define ENC_DATA_LOW() (GPIO_BC(BOARD_ENC_DATA_PORT) = BOARD_ENC_DATA_PIN)

/* 只改 CTLn 中本引脚的 4 个模式位 (PB3 / PB4 在 CTL0, PA15 在 CTL1) | Set the 4 mode bits of one pin */
static inline void enc_pin_mode(uint32_t gpio_periph, uint32_t pin, uint32_t mode)
{
    const uint32_t idx = 31U - (uint32_t)__CLZ(pin);
    volatile uint32_t *ctl = (idx < 8U) ? &GPIO_CTL0(gpio_periph) : &GPIO_CTL1(gpio_periph);
    const uint32_t shift = (idx & 7U) * 4U;

    *ctl = (*ctl & ~(0xFU << shift)) | (mode << shift);
}

/* 等到周期计数器到达 target (有符号比较, 计数器回绕也正确) | Spin until the cycle counter reaches target */
static inline void enc_wait_until(uint32_t target)
{
    while ((int32_t)(DWT->CYCCNT - target) < 0)
    {
    }
}

/* 等 SPI 标志达到期望值, 超时返回 1 | Wait for a flag; returns 1 on timeout */
static uint8_t enc_wait_flag(uint32_t flag, FlagStatus expected)
{
    const uint32_t deadline = DWT->CYCCNT + ENC_FLAG_TIMEOUT_CYCLES;

    while (spi_i2s_flag_get(BOARD_ENC_SPI, flag) != expected)
    {
        if ((int32_t)(DWT->CYCCNT - deadline) >= 0)
        {
            return 1U;
        }
    }
    return 0U;
}

void kth5502_bus_init(void)
{
    /* DWT 命令位定时要用的周期计数器 | Cycle counter used by the software command bits */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/* 软件打出一串命令字节 (位与位、字节与字节之间都不留空隙)。release_after = 1 时, 最后一位被采样后
 * 立刻把 DATA 切回输入交给芯片回数据 (调用方已关中断, 这里不会再被打断)
 * | Shift out the command bytes in software */
static void enc_send_bytes(const uint8_t *tx, uint8_t ntx, uint8_t release_after)
{
    uint8_t i;

    for (i = 0U; i < ntx; i++)
    {
        uint8_t v = tx[i];
        uint8_t bit;

        for (bit = 0U; bit < 8U; bit++)
        {
            const uint32_t t0 = DWT->CYCCNT;
            const uint8_t is_last = ((i == (uint8_t)(ntx - 1U)) && (bit == 7U) && (release_after != 0U)) ? 1U : 0U;

            ENC_SCK_LOW();
            if ((v & 0x80U) != 0U)
            {
                ENC_DATA_HIGH();
            }
            else
            {
                ENC_DATA_LOW();
            }
            enc_wait_until(t0 + (ENC_BIT_CYCLES / 2U));
            ENC_SCK_HIGH(); /* 上升沿: 芯片采样 | rising edge: the chip samples */
            if (is_last != 0U)
            {
                enc_wait_until(t0 + (ENC_BIT_CYCLES / 2U) + ENC_LAST_BIT_HOLD_CYCLES);
                /* 释放 DATA (输入; OCTL 是最后一位的电平, 只决定弱上下拉的方向, 无影响) | Release DATA */
                enc_pin_mode(BOARD_ENC_DATA_PORT, BOARD_ENC_DATA_PIN, ENC_MODE_IPU);
            }
            else
            {
                enc_wait_until(t0 + ENC_BIT_CYCLES);
            }
            v = (uint8_t)(v << 1);
        }
    }
}

/* 硬件 SPI0 连续收 nrx 字节: 发哑元只是为了产生时钟 (MOSI 没接线)。
 * 第 i 个字节刚开始移位 (TBE 置位) 就把第 i + 1 个哑元排进发送缓冲, 字节之间不留空隙。
 * 返回 1 = 收齐, 0 = 超时 (芯片没接 / 时序不对时不会死等) | Hardware SPI0: shift in the reply */
static uint8_t enc_receive_bytes(uint8_t *rx, uint8_t nrx)
{
    uint8_t i;

    /* 过载标志: 上一帧的接收数据没被读走, 说明帧时序被破坏 (正常运行应为 0) | Flag an overrun */
    if (spi_i2s_flag_get(BOARD_ENC_SPI, SPI_FLAG_RXORERR) != RESET)
    {
        g_kth5502.flags |= KTH5502_F_SPI_OVERRUN;
    }
    /* 清掉残留的接收数据 / 过载标志 (先读 DATA 再读 STAT) | Drop stale RX data */
    (void)SPI_DATA(BOARD_ENC_SPI);
    (void)SPI_STAT(BOARD_ENC_SPI);

    spi_i2s_data_transmit(BOARD_ENC_SPI, 0xFFU);
    for (i = 0U; i < nrx; i++)
    {
        if ((uint8_t)(i + 1U) < nrx)
        {
            if (enc_wait_flag(SPI_FLAG_TBE, SET) != 0U)
            {
                return 0U;
            }
            spi_i2s_data_transmit(BOARD_ENC_SPI, 0xFFU);
        }
        if (enc_wait_flag(SPI_FLAG_RBNE, SET) != 0U)
        {
            return 0U;
        }
        rx[i] = (uint8_t)spi_i2s_data_receive(BOARD_ENC_SPI);
    }

    /* 等最后一个字节移完再抬高片选 | Wait until the last bit is out before releasing CS */
    return (uint8_t)(1U - enc_wait_flag(SPI_FLAG_TRANS, RESET));
}

uint8_t kth5502_bus_xfer(const uint8_t *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx)
{
    const uint8_t has_tx = ((ntx != 0U) && (tx != 0)) ? 1U : 0U;
    const uint8_t has_rx = ((nrx != 0U) && (rx != 0)) ? 1U : 0U;
    const uint32_t cycles_start = DWT->CYCCNT;
    const uint32_t primask = __get_PRIMASK();
    uint8_t ok = 1U;
    uint32_t cycles;

    __disable_irq(); /* 整帧关中断, 见文件头 | Whole frame with interrupts masked */

    BOARD_ENC_CSN_LOW();

    /* 命令阶段: SCK / DATA 切 GPIO 输出。SCK 的输出锁存事先为 1 (空闲高), 切换时无毛刺;
     * DATA 的锁存先写第一位的值再切输出 | Command phase: SCK & DATA as GPIO outputs */
    ENC_SCK_HIGH();
    enc_pin_mode(BOARD_ENC_SCK_PORT, BOARD_ENC_SCK_PIN, ENC_MODE_OUT_PP);
    if (has_tx != 0U)
    {
        if ((tx[0] & 0x80U) != 0U)
        {
            ENC_DATA_HIGH();
        }
        else
        {
            ENC_DATA_LOW();
        }
        enc_pin_mode(BOARD_ENC_DATA_PORT, BOARD_ENC_DATA_PIN, ENC_MODE_OUT_PP);
        enc_send_bytes(tx, ntx, has_rx);
    }
    else
    {
        enc_pin_mode(BOARD_ENC_DATA_PORT, BOARD_ENC_DATA_PIN, ENC_MODE_IPU);
    }

    /* 应答阶段: SCK 交回 SPI0 (Mode 3 空闲高, 无毛刺), DATA 已是输入 | Reply phase: hardware SPI0 */
    ENC_SCK_HIGH();
    enc_pin_mode(BOARD_ENC_SCK_PORT, BOARD_ENC_SCK_PIN, ENC_MODE_AF_PP);
    if (has_rx != 0U)
    {
        if (enc_receive_bytes(rx, nrx) == 0U)
        {
            ok = 0U;
            g_kth5502.spi_timeouts++;
        }
    }
    else
    {
        enc_pin_mode(BOARD_ENC_DATA_PORT, BOARD_ENC_DATA_PIN, ENC_MODE_IPU);
    }

    BOARD_ENC_CSN_HIGH(); /* 片选拉高后芯片释放 DATA | The chip releases DATA when SENB is high */

    __set_PRIMASK(primask);

    /* 一帧的耗时 [内核时钟] (调试用: 读角度帧约 11us = 1320 个时钟 @ 120 MHz) | Frame duration */
    cycles = DWT->CYCCNT - cycles_start;
    g_kth5502.frame_cycles = cycles;
    if (cycles > g_kth5502.frame_cycles_max)
    {
        g_kth5502.frame_cycles_max = cycles;
    }
    return ok;
}
