/**
 * \file kth5502.c
 * \brief KTH5502 磁编码器驱动: 协议解析 / CRC 覆盖格式自动识别 / 初始化状态机 / 周期读数
 *        KTH5502 driver: frame parsing, CRC coverage auto-detection, init state machine, sampling
 *
 * 与硬件无关; 三线 SPI 帧时序见 kth5502_bus.c (硬件 SPI0 收 + 软件发命令字节)。
 */
#include <string.h>
#include "kth5502.h"

typedef enum
{
    KTH_ST_WAIT_POWER = 0, /* 上电延时, 期间不通信 */
    KTH_ST_EXIT,           /* 退出测量模式 (MCU 复位不会复位芯片), 等一个测量周期 */
    KTH_ST_CONFIG,         /* 配置寄存器并进入连续测量模式 */
    KTH_ST_CRC_DETECT,     /* CRC 覆盖格式识别 */
    KTH_ST_RUN             /* 周期读角度 (电流环中断调用 kth5502_sample) */
} kth_state_t;

/* 退出测量模式后等待的时间 [ms]: 手册要求等一个测量周期再做其他操作 (出厂滤波深度下实测约 0.7ms) */
#define KTH5502_EXIT_WAIT_MS 5U

/* CRC 关闭时的跳变过滤: 相邻两帧 (一个 PWM 周期) 机械角跳变超过此值视为坏帧。
 * 8192 = 45 度, 相当于 150000rpm, 真实运动不可能达到 */
#define KTH5502_JUMP_THR 8192

kth5502_dev_t g_kth5502;

/* -------------------------------------------------------------------------- */
/*  CRC8/ITU: poly=0x07, init=0x00, MSB 先行, 结果异或 0x55                      */
/* -------------------------------------------------------------------------- */

/* 续算 (不含末尾异或), 便于多种字节覆盖格式复用 */
static uint8_t kth_crc8_update(uint8_t crc, const uint8_t *data, uint8_t len)
{
    while ((len--) != 0U)
    {
        crc = g_kth5502.crc_tab[(uint8_t)(crc ^ *data++)];
    }
    return crc;
}

static void kth_crc_tab_init(void)
{
    uint16_t i;

    for (i = 0U; i < 256U; i++)
    {
        uint8_t crc = (uint8_t)i;
        uint8_t bit;

        for (bit = 0U; bit < 8U; bit++)
        {
            if ((crc & 0x80U) != 0U)
            {
                crc = (uint8_t)((crc << 1) ^ 0x07U);
            }
            else
            {
                crc = (uint8_t)(crc << 1);
            }
        }
        g_kth5502.crc_tab[i] = crc;
    }
}

/* 角度帧 rx = [Status, Angle[15:8], Angle[7:0], CRC]; 按指定覆盖格式算 CRC 并比对 */
static uint8_t kth_crc_match(uint8_t variant, const uint8_t *rx)
{
    static const uint8_t zero[2] = {0U, 0U};
    const uint8_t *angle = &rx[1];
    uint8_t crc;

    switch (variant)
    {
    case KTH5502_CRC_ANG_PAD:
        crc = kth_crc8_update(kth_crc8_update(0U, angle, 2U), zero, 2U);
        break;
    case KTH5502_CRC_PAD_ANG:
        crc = kth_crc8_update(kth_crc8_update(0U, zero, 2U), angle, 2U);
        break;
    case KTH5502_CRC_STA_ANG_PAD:
        crc = kth_crc8_update(kth_crc8_update(0U, rx, 3U), zero, 2U);
        break;
    case KTH5502_CRC_STA_PAD_ANG:
        /* Status 字节本身也要走一遍移位 (从 0 起算), 不能直接当作 CRC 当前值 */
        crc = kth_crc8_update(kth_crc8_update(kth_crc8_update(0U, rx, 1U), zero, 2U), angle, 2U);
        break;
    default:
        return 0U;
    }
    return ((uint8_t)(crc ^ 0x55U) == rx[3]) ? 1U : 0U;
}

/* -------------------------------------------------------------------------- */
/*  角度帧校验                                                                  */
/* -------------------------------------------------------------------------- */

/* 校验一帧角度, 有效则输出角度原始值并返回 1 */
static uint8_t kth_check_angle_frame(const uint8_t *rx, uint16_t *raw_out)
{
    uint16_t ang;
    int16_t diff;

    if ((rx[0] & KTH5502_ST_FAIL) != 0U)
    {
        return 0U; /* 命令无效 */
    }
    ang = (uint16_t)(((uint16_t)rx[1] << 8) | rx[2]);

    if (g_kth5502.crc_variant != KTH5502_CRC_NONE)
    {
        if (kth_crc_match((uint8_t)g_kth5502.crc_variant, rx) == 0U)
        {
            /* CRC 不符: 若格式尚待定 (识别时几种格式并列), 用这一帧在并列的格式里重新判定;
             * 转子停在角度 0 时各格式的 CRC 相同, 角度一动就能区分 */
            if (g_kth5502.crc_tie_mask == 0U)
            {
                return 0U;
            }
            {
                uint8_t mask = 0U;
                uint8_t v;

                for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
                {
                    if (((g_kth5502.crc_tie_mask & (uint8_t)(1U << v)) != 0U) &&
                        (kth_crc_match(v, rx) != 0U))
                    {
                        mask = (uint8_t)(mask | (uint8_t)(1U << v));
                    }
                }
                if (mask == 0U)
                {
                    return 0U; /* 并列的格式都对不上: 是真正的坏帧 */
                }
                for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
                {
                    if ((mask & (uint8_t)(1U << v)) != 0U)
                    {
                        g_kth5502.crc_variant = (int8_t)v;
                        break;
                    }
                }
                g_kth5502.crc_tie_mask = mask;
            }
        }
        g_kth5502.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }

    /* CRC 不可用: 与上一有效帧比较, 跳变过大视为坏帧;
     * 连续 3 帧相互一致 (说明不是孤立坏点) 才接受新位置 */
    if (g_kth5502.jump_inited == 0U)
    {
        g_kth5502.jump_inited = 1U; /* 第一帧没有参考, 直接采信 */
        *raw_out = ang;
        return 1U;
    }
    diff = (int16_t)(ang - g_kth5502.raw);
    if ((diff <= KTH5502_JUMP_THR) && (diff >= -KTH5502_JUMP_THR))
    {
        g_kth5502.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }
    diff = (int16_t)(ang - g_kth5502.pend_raw);
    if ((diff > -1024) && (diff < 1024))
    {
        g_kth5502.pend_cnt++;
    }
    else
    {
        g_kth5502.pend_cnt = 0U;
    }
    g_kth5502.pend_raw = ang;
    if (g_kth5502.pend_cnt >= 3U)
    {
        g_kth5502.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }
    return 0U;
}

/* 发送读角度帧 (0x44), 芯片回 [Status, Angle hi, Angle lo, CRC]; 返回 0 = 总线超时, rx 无效 */
static uint8_t kth_read_angle_frame(uint8_t rx[4])
{
    const uint8_t tx = (uint8_t)(KTH5502_CMD_READ_MEAS | KTH5502_X_ANGLE);

    return kth5502_bus_xfer(&tx, 1U, rx, 4U);
}

/* -------------------------------------------------------------------------- */
/*  芯片配置: 读改写 DIG_FLT (连续测量), 进入 CM 连续测量模式                     */
/* -------------------------------------------------------------------------- */

static void kth_config_chip(void)
{
    uint8_t tx[4];
    uint8_t rx[3];
    uint16_t reg = 0U;
    uint8_t read_ok = 0U;

    /* 读 DIG_FLT: 0x50, ADDR<<2 -> Status, REG[15:8], REG[7:0] */
    tx[0] = KTH5502_CMD_READ_REG;
    tx[1] = (uint8_t)(KTH5502_REG_DIG_FLT << 2);
    rx[0] = 0xFFU;
    rx[1] = 0xFFU;
    rx[2] = 0xFFU;
    (void)kth5502_bus_xfer(tx, 2U, rx, 3U);
    g_kth5502.status = rx[0];
    g_kth5502.status_readreg = rx[0];
    if ((rx[0] & KTH5502_ST_FAIL) == 0U)
    {
        reg = (uint16_t)(((uint16_t)rx[1] << 8) | rx[2]);
        g_kth5502.dig_flt_reg = reg;
        read_ok = 1U;
    }

#if (KTH5502_CFG_DIG_FLT != 0U)
    /* 只有读回可信时才改写: 保留位 [15:13] 必须原样写回, 读到脏数据时贸然写入
     * 会破坏出厂配置 (手册: RESERVED 内部出厂配置, 用户不可操作改写) */
    if (read_ok != 0U)
    {
        if (KTH5502_DIG_FILT_CTRL <= 7U)
        {
            /* 保留 [15:13], digCtrl[12:10] = 配置值, CM_measTime[9:0] = 0 (连续测量) */
            reg = (uint16_t)((reg & 0xE000U) | ((uint16_t)(KTH5502_DIG_FILT_CTRL & 0x7U) << 10));
        }
        else
        {
            reg = (uint16_t)(reg & 0xFC00U); /* 仅清 CM_measTime, 保留出厂滤波深度 */
        }
        tx[0] = KTH5502_CMD_WRITE_REG;
        tx[1] = (uint8_t)(reg >> 8);
        tx[2] = (uint8_t)reg;
        tx[3] = (uint8_t)(KTH5502_REG_DIG_FLT << 2);
        rx[0] = 0xFFU;
        (void)kth5502_bus_xfer(tx, 4U, rx, 1U);
        g_kth5502.status_write_reg = rx[0];
        g_kth5502.flags |= KTH5502_F_DIGFLT_WR;
    }
#endif

    /* 进入 CM 连续测量模式: 0x16 -> Status */
    tx[0] = KTH5502_CMD_CONT_MEAS;
    rx[0] = 0xFFU;
    (void)kth5502_bus_xfer(tx, 1U, rx, 1U);
    g_kth5502.status = rx[0];
    g_kth5502.status_config = rx[0];
    if (((rx[0] & KTH5502_ST_FAIL) == 0U) && ((rx[0] & KTH5502_ST_CM) != 0U))
    {
        g_kth5502.flags |= KTH5502_F_CM;
    }

    if (read_ok == 0U)
    {
        g_kth5502.flags |= KTH5502_F_NO_RESP;
    }
}

/* 识别 CRC 覆盖格式: 得票最多的格式为正确格式。CRC 只有 8 位, 一帧碰巧撞上的概率
 * 是 1/256, 所以只要它拿到半数以上的票就足以确认 (允许识别期间有坏帧)。
 * 若有格式得票并列 (转子恰好停在角度 0), 先取其中第一个并记下并列位图, 待定 */
static void kth_crc_variant_decide(void)
{
    uint8_t best = 0U;
    uint8_t v;

    for (v = 1U; v < KTH5502_CRC_VARIANT_NUM; v++)
    {
        if (g_kth5502.det_vote[v] > g_kth5502.det_vote[best])
        {
            best = v;
        }
    }
    if ((g_kth5502.det_valid >= (uint8_t)(KTH5502_CRC_DETECT_FRAMES / 2U)) &&
        (g_kth5502.det_vote[best] >= (uint8_t)(g_kth5502.det_valid / 2U)))
    {
        g_kth5502.crc_variant = (int8_t)best;
        g_kth5502.flags |= KTH5502_F_CRC;
        for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
        {
            if (g_kth5502.det_vote[v] == g_kth5502.det_vote[best])
            {
                g_kth5502.crc_tie_mask = (uint8_t)(g_kth5502.crc_tie_mask | (uint8_t)(1U << v));
            }
        }
    }
    else
    {
        g_kth5502.crc_variant = KTH5502_CRC_NONE;
        g_kth5502.flags |= KTH5502_F_CRC_UNKNOWN;
    }
}

/* -------------------------------------------------------------------------- */
/*  对外接口                                                                    */
/* -------------------------------------------------------------------------- */

void kth5502_init(void)
{
    uint8_t i;

    memset((void *)&g_kth5502, 0, sizeof(g_kth5502));
    g_kth5502.crc_variant = KTH5502_CRC_NONE;
    g_kth5502.state = (uint8_t)KTH_ST_WAIT_POWER;
    for (i = 0U; i < KTH5502_CRC_VARIANT_NUM; i++)
    {
        g_kth5502.det_vote[i] = 0U;
    }
    kth_crc_tab_init();
    kth5502_bus_init();
}

void kth5502_poll_1ms(void)
{
    uint8_t rx[4];
    uint8_t v;

    switch (g_kth5502.state)
    {
    case (uint8_t)KTH_ST_WAIT_POWER:
        g_kth5502.powerup_ms++;
        if (g_kth5502.powerup_ms >= KTH5502_POWER_UP_MS)
        {
            g_kth5502.powerup_ms = 0U;
            g_kth5502.state = (uint8_t)KTH_ST_EXIT;
        }
        break;

    case (uint8_t)KTH_ST_EXIT:
        /* 芯片处于 CM 测量模式时只接受读测量帧, 不接受读写寄存器 (手册 9.3)。MCU 复位 (看门狗 / 调试器)
         * 不会复位芯片, 上一次运行留下的测量模式要先退出: 0x80 -> Status, 然后等一个测量周期
         * | leave a measurement mode left over from a previous run, wait one measurement period */
        if (g_kth5502.powerup_ms == 0U)
        {
            const uint8_t tx_exit = KTH5502_CMD_EXIT_MEAS;
            uint8_t rx_exit = 0xFFU;

            (void)kth5502_bus_xfer(&tx_exit, 1U, &rx_exit, 1U);
            g_kth5502.status = rx_exit;
        }
        g_kth5502.powerup_ms++;
        if (g_kth5502.powerup_ms >= KTH5502_EXIT_WAIT_MS)
        {
            g_kth5502.powerup_ms = 0U;
            g_kth5502.state = (uint8_t)KTH_ST_CONFIG;
        }
        break;

    case (uint8_t)KTH_ST_CONFIG:
        kth_config_chip();
        g_kth5502.det_frames = 0U;
        g_kth5502.det_valid = 0U;
        for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
        {
            g_kth5502.det_vote[v] = 0U;
        }
        g_kth5502.state = (uint8_t)KTH_ST_CRC_DETECT;
        break;

    case (uint8_t)KTH_ST_CRC_DETECT:
        if ((kth_read_angle_frame(rx) != 0U) && ((rx[0] & KTH5502_ST_FAIL) == 0U))
        {
            g_kth5502.status = rx[0];
            g_kth5502.det_valid++;
            for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
            {
                g_kth5502.det_vote[v] = (uint8_t)(g_kth5502.det_vote[v] + kth_crc_match(v, rx));
            }
        }
        g_kth5502.det_frames++;
        if (g_kth5502.det_frames >= KTH5502_CRC_DETECT_FRAMES)
        {
            kth_crc_variant_decide();
            g_kth5502.state = (uint8_t)KTH_ST_RUN; /* 此后总线只由快环使用 | from now on the ISR owns the bus */
            g_kth5502.flags |= KTH5502_F_READY;
        }
        break;

    default:
        break;
    }
}

uint8_t kth5502_sample(void)
{
    uint8_t rx[4] = {0xFFU, 0xFFU, 0xFFU, 0xFFU};
    uint16_t raw = 0U;
    uint8_t roll;

    if (g_kth5502.state != (uint8_t)KTH_ST_RUN)
    {
        return 0U; /* 未就绪: 总线由主循环初始化流程占用 */
    }
    g_kth5502.frame_count++;

    if (kth_read_angle_frame(rx) == 0U)
    {
        /* 总线超时: 按坏帧处理 | Bus timeout counts as a bad frame */
        g_kth5502.valid = 0U;
        if (g_kth5502.consec_err < 0xFFFFU)
        {
            g_kth5502.consec_err++;
        }
        g_kth5502.total_err++;
        if (g_kth5502.consec_err >= KTH5502_FAULT_CONSEC_ERR)
        {
            g_kth5502.fault = 1U;
        }
        return 1U;
    }

    /* 芯片每完成一组测量 Roll_cnt 加 1: 统计刷新次数, 用来判断角度更新率
     * | Count Status.Roll_cnt changes to measure the chip's update rate */
    roll = (uint8_t)(rx[0] & KTH5502_ST_ROLL_MASK);
    if (roll != g_kth5502.roll_prev)
    {
        g_kth5502.roll_changes++;
        g_kth5502.roll_prev = roll;
    }

    g_kth5502.status = rx[0];
    g_kth5502.last_rx[0] = rx[0];
    g_kth5502.last_rx[1] = rx[1];
    g_kth5502.last_rx[2] = rx[2];
    g_kth5502.last_rx[3] = rx[3];
    if (kth_check_angle_frame(rx, &raw) != 0U)
    {
        g_kth5502.raw = raw;
        g_kth5502.valid = 1U;
        g_kth5502.consec_err = 0U;
        g_kth5502.total_ok++;
        g_kth5502.fault = 0U;
    }
    else
    {
        g_kth5502.valid = 0U;
        if (g_kth5502.consec_err < 0xFFFFU)
        {
            g_kth5502.consec_err++;
        }
        g_kth5502.total_err++;
        if (g_kth5502.consec_err >= KTH5502_FAULT_CONSEC_ERR)
        {
            g_kth5502.fault = 1U;
        }
    }
    return 1U;
}

uint8_t kth5502_is_ready(void)
{
    return ((g_kth5502.flags & KTH5502_F_READY) != 0U) ? 1U : 0U;
}

uint8_t kth5502_is_fault(void)
{
    return g_kth5502.fault;
}
