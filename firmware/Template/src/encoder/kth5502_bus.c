/**
 * \file kth5502_bus.c
 * \brief KTH5502 三线半双工 SPI 时序 (GD32F303, 软件 GPIO 时序)
 *
 * 接线 (板级头文件 DEV_ENC_xxx 宏, 按实际接线修改):
 *   DEV_ENC_SCK_x   -> KTH5502 SCK  (pin 7, 时钟, 空闲高电平)
 *   DEV_ENC_DATA_x  -> KTH5502 DATA (pin 6, SDI/SDO 共用, 双向)
 *   DEV_ENC_CSN_x   -> KTH5502 SENB (pin 8, 片选, 低有效)
 *   KTH5502 MODE (pin 2) 必须由硬件接 GND: 低电平才是 I2C/SPI 模式。
 *
 * 时序 (数据手册 9.7, Mode 3: CPOL=1, CPHA=1):
 *   空闲: SCK=1, CSN=1, DATA=输入上拉 (芯片 SDO 高阻)
 *   写位: SCK 下降沿 -> 更新 DATA -> 半周期 -> SCK 上升沿 (芯片采样) -> 半周期
 *   读位: SCK 下降沿 (芯片更新 SDO, <= 50ns) -> 半周期 -> 读 DATA -> SCK 上升沿
 *   命令字最后一位被采样后立即把 DATA 切为输入, 交给芯片驱动应答。
 *   半周期 >= ~120ns, 时钟周期 >= 240ns (手册下限 200ns)。
 *
 * 为什么用软件时序而不是 SPI 外设:
 *   KTH5502 的命令和应答共用一根 DATA 线。GD32 的 SPI 外设工作在半双工主接收模式时
 *   时钟是连续的, 无法在"发完 1 字节命令、DATA 切输入、再精确收 N 字节"处确定地停下,
 *   容易多出时钟破坏帧结构。一帧只有 40 位, 软件时序约 9us, 且与 ADC 转换并行 (见
 *   ZF_EVB_L24V1_timer0_irq_handle), 不额外占用中断时间。默认引脚 PB3/PB4/PB5 同时是
 *   SPI0 重映射 / SPI2 的 SCK/MISO/MOSI, 以后改硬件 SPI 不用改线。
 */
#include "gd32f30x.h"
#include "kth5502.h"
#include "app_dev.h" /* 板级 DEV_ENC_xxx 引脚定义 */

#define ENC_SCK_HIGH() (GPIO_BOP(DEV_ENC_SCK_PORT) = DEV_ENC_SCK_PIN)
#define ENC_SCK_LOW()  (GPIO_BC(DEV_ENC_SCK_PORT) = DEV_ENC_SCK_PIN)
#define ENC_CSN_HIGH() (GPIO_BOP(DEV_ENC_CSN_PORT) = DEV_ENC_CSN_PIN)
#define ENC_CSN_LOW()  (GPIO_BC(DEV_ENC_CSN_PORT) = DEV_ENC_CSN_PIN)
#define ENC_DATA_HIGH() (GPIO_BOP(DEV_ENC_DATA_PORT) = DEV_ENC_DATA_PIN)
#define ENC_DATA_LOW()  (GPIO_BC(DEV_ENC_DATA_PORT) = DEV_ENC_DATA_PIN)
#define ENC_DATA_READ() ((GPIO_ISTAT(DEV_ENC_DATA_PORT) & DEV_ENC_DATA_PIN) != 0U)

/* DATA 引脚 4 位模式值 (CTL[1:0] << 2 | MD[1:0], 与库 gpio_init 的编码一致) */
#define ENC_DATA_MODE_OUT ((GPIO_MODE_OUT_PP & 0x0FU) | GPIO_OSPEED_10MHZ)
#define ENC_DATA_MODE_IN  (GPIO_MODE_IPU & 0x0FU)

/* 半周期延时: 两次 GPIO 写之间除了 NOP 还有指令/总线开销 (约 4~6 个周期),
 * 加 10 个 NOP 后 SCK 低/高电平各约 120~150ns, 时钟周期 >= 240ns,
 * 满足手册下限 200ns 并留 20% 以上余量 (含编译器内联/优化差异) */
static inline void enc_half_delay(void)
{
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
    __NOP();
}

/* DATA 引脚方向切换: 只改 CTLn 中本引脚的 4 个模式位 */
static void enc_data_mode(uint32_t mode)
{
    uint32_t pin = DEV_ENC_DATA_PIN;
    uint32_t idx = 31U - (uint32_t)__CLZ(pin);
    volatile uint32_t *ctl = (idx < 8U) ? &GPIO_CTL0(DEV_ENC_DATA_PORT) : &GPIO_CTL1(DEV_ENC_DATA_PORT);
    uint32_t shift = (idx & 7U) * 4U;
    uint32_t reg = *ctl;

    reg = (reg & ~(0xFU << shift)) | (mode << shift);
    if (mode == ENC_DATA_MODE_IN)
    {
        /* 输入上拉: OCTL=1 选择上拉 (芯片释放 DATA 时线电平确定) */
        GPIO_BOP(DEV_ENC_DATA_PORT) = pin;
    }
    *ctl = reg;
}

void kth5502_bus_init(void)
{
    /* 先写好输出锁存再切输出, 避免上电毛刺: SCK/CSN 空闲为高 */
    ENC_SCK_HIGH();
    ENC_CSN_HIGH();
    gpio_init(DEV_ENC_SCK_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_10MHZ, DEV_ENC_SCK_PIN);
    gpio_init(DEV_ENC_CSN_PORT, GPIO_MODE_OUT_PP, GPIO_OSPEED_10MHZ, DEV_ENC_CSN_PIN);
    enc_data_mode(ENC_DATA_MODE_IN);
}

/* 发送一字节; release_after: 最后一位被采样后把 DATA 切为输入 */
static void enc_write_byte(uint8_t v, uint8_t release_after)
{
    uint8_t i;

    for (i = 0U; i < 7U; i++)
    {
        ENC_SCK_LOW();
        if ((v & 0x80U) != 0U)
        {
            ENC_DATA_HIGH();
        }
        else
        {
            ENC_DATA_LOW();
        }
        enc_half_delay();
        ENC_SCK_HIGH();
        enc_half_delay();
        v = (uint8_t)(v << 1);
    }

    /* 第 8 位: 上升沿采样后保持 th(SI) >= 5ns 即释放 DATA */
    ENC_SCK_LOW();
    if ((v & 0x80U) != 0U)
    {
        ENC_DATA_HIGH();
    }
    else
    {
        ENC_DATA_LOW();
    }
    enc_half_delay();
    ENC_SCK_HIGH();
    __NOP();
    __NOP();
    if (release_after != 0U)
    {
        enc_data_mode(ENC_DATA_MODE_IN);
    }
    enc_half_delay();
}

static uint8_t enc_read_byte(void)
{
    uint8_t v = 0U;
    uint8_t i;

    for (i = 0U; i < 8U; i++)
    {
        ENC_SCK_LOW();
        enc_half_delay(); /* 芯片 SDO 有效 <= 50ns */
        v = (uint8_t)(v << 1);
        if (ENC_DATA_READ() != 0U)
        {
            v |= 1U;
        }
        ENC_SCK_HIGH();
        enc_half_delay();
    }
    return v;
}

uint8_t kth5502_bus_xfer(const uint8_t *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx)
{
    uint8_t i;

    ENC_CSN_LOW();
    if ((ntx != 0U) && (tx != 0))
    {
        enc_data_mode(ENC_DATA_MODE_OUT);
        for (i = 0U; i < ntx; i++)
        {
            /* 命令最后一位之后若还要读应答, DATA 立即交给芯片 */
            enc_write_byte(tx[i], (uint8_t)(((i == (uint8_t)(ntx - 1U)) && (nrx != 0U)) ? 1U : 0U));
        }
    }
    if ((nrx != 0U) && (rx != 0))
    {
        if ((ntx == 0U) || (tx == 0))
        {
            enc_data_mode(ENC_DATA_MODE_IN);
        }
        for (i = 0U; i < nrx; i++)
        {
            rx[i] = enc_read_byte();
        }
    }
    ENC_CSN_HIGH(); /* 片选拉高后芯片释放 SDO */
    return 1U;
}
