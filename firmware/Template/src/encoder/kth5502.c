/**
 * \file kth5502.c
 * \brief KTH5502LVPS 磁编码器驱动: 协议解析 / CRC 覆盖格式自动识别 / 初始化状态机
 *
 * 与硬件无关 (可在主机上做单元测试); 三线 GPIO 时序见 kth5502_bus.c。
 */
#include "kth5502.h"

typedef enum
{
    KTH_ST_WAIT_POWER = 0, /* 上电延时, 期间不通信 */
    KTH_ST_CONFIG,         /* 配置寄存器并进入连续测量模式 */
    KTH_ST_CRC_DETECT,     /* CRC 覆盖格式识别 */
    KTH_ST_RUN             /* 周期读角度 (电流环中断调用 kth5502_sample) */
} kth_state_t;

/* CRC 关闭时的跳变过滤: 相邻两帧 (一个 PWM 周期) 机械角跳变超过此值视为坏帧。
 * 8192 = 45 度, 相当于 150000rpm, 真实运动不可能达到 */
#define KTH5502_JUMP_THR 8192

typedef struct
{
    /* 中断与主循环共享, 均为单次访问即原子 */
    volatile uint16_t raw;        /* 最近一帧有效角度原始值 */
    volatile uint8_t valid;       /* 最近一帧是否有效 */
    volatile uint8_t status;      /* 最近一帧 Status */
    volatile uint16_t consec_err; /* 连续坏帧数 */
    volatile uint32_t total_err;  /* 累计坏帧数 */
    volatile uint32_t total_ok;   /* 累计有效帧数 */

    /* 仅主循环在进入 RUN 之前访问 */
    uint8_t flags;
    int8_t crc_variant;
    uint8_t state;
    uint16_t powerup_ms;
    uint8_t det_frames;
    uint8_t det_valid;
    uint8_t det_vote[KTH5502_CRC_VARIANT_NUM];

    /* 中断访问: 识别阶段得票并列的格式 (转子恰停在角度为 0 等退化位置时无法区分),
     * 位图非 0 表示 crc_variant 暂定, 待角度变化后的第一帧再最终判定 */
    uint8_t crc_tie_mask;

    /* 跳变过滤状态 (仅中断访问) */
    uint16_t pend_raw;
    uint8_t pend_cnt;
    uint8_t jump_inited; /* 跳变过滤已有参考帧 */

    uint8_t crc_tab[256]; /* CRC8/ITU 查表表 */
} kth5502_dev_t;

static kth5502_dev_t s_kth;

/* -------------------------------------------------------------------------- */
/*  CRC8/ITU: poly=0x07, init=0x00, MSB 先行, 结果异或 0x55                      */
/* -------------------------------------------------------------------------- */

/* 续算 (不含末尾异或), 便于多种字节覆盖格式复用 */
static uint8_t kth_crc8_update(uint8_t crc, const uint8_t *data, uint8_t len)
{
    while ((len--) != 0U)
    {
        crc = s_kth.crc_tab[(uint8_t)(crc ^ *data++)];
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
        s_kth.crc_tab[i] = crc;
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

    if (s_kth.crc_variant != KTH5502_CRC_NONE)
    {
        if (kth_crc_match((uint8_t)s_kth.crc_variant, rx) == 0U)
        {
            /* CRC 不符: 若格式尚待定 (识别时几种格式并列), 用这一帧在并列的格式里重新判定;
             * 转子停在角度 0 时各格式的 CRC 相同, 角度一动就能区分 */
            if (s_kth.crc_tie_mask == 0U)
            {
                return 0U;
            }
            {
                uint8_t mask = 0U;
                uint8_t v;

                for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
                {
                    if (((s_kth.crc_tie_mask & (uint8_t)(1U << v)) != 0U) &&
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
                        s_kth.crc_variant = (int8_t)v;
                        break;
                    }
                }
                s_kth.crc_tie_mask = mask;
            }
        }
        s_kth.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }

    /* CRC 不可用: 与上一有效帧比较, 跳变过大视为坏帧;
     * 连续 3 帧相互一致 (说明不是孤立坏点) 才接受新位置 */
    if (s_kth.jump_inited == 0U)
    {
        s_kth.jump_inited = 1U; /* 第一帧没有参考, 直接采信 */
        *raw_out = ang;
        return 1U;
    }
    diff = (int16_t)(ang - s_kth.raw);
    if ((diff <= KTH5502_JUMP_THR) && (diff >= -KTH5502_JUMP_THR))
    {
        s_kth.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }
    diff = (int16_t)(ang - s_kth.pend_raw);
    if ((diff > -1024) && (diff < 1024))
    {
        s_kth.pend_cnt++;
    }
    else
    {
        s_kth.pend_cnt = 0U;
    }
    s_kth.pend_raw = ang;
    if (s_kth.pend_cnt >= 3U)
    {
        s_kth.pend_cnt = 0U;
        *raw_out = ang;
        return 1U;
    }
    return 0U;
}

/* 发送读角度帧 (0x44), 返回 1 表示总线传输完成 */
static uint8_t kth_read_angle_frame(uint8_t rx[4])
{
    uint8_t tx = (uint8_t)(KTH5502_CMD_READ_MEAS | KTH5502_X_ANGLE);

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
    if (kth5502_bus_xfer(tx, 2U, rx, 3U) != 0U)
    {
        s_kth.status = rx[0];
        if ((rx[0] & KTH5502_ST_FAIL) == 0U)
        {
            reg = (uint16_t)(((uint16_t)rx[1] << 8) | rx[2]);
            read_ok = 1U;
        }
    }

#if (KTH5502_CFG_DIG_FLT != 0U)
    /* 只有读回可信时才改写: 保留位 [15:13] 必须原样写回, 读到脏数据时贸然写入
     * 会破坏出厂配置 (手册: RESERVED 内部出厂配置, 用户不可操作改写) */
    if (read_ok != 0U)
    {
        if (KTH5502_DIG_FILT_CTRL <= 7U)
        {
            reg = (uint16_t)((reg & 0xE400U) | ((uint16_t)(KTH5502_DIG_FILT_CTRL & 0x7U) << 10));
        }
        else
        {
            reg = (uint16_t)(reg & 0xFC00U); /* 仅清 CM_measTime, 保留出厂滤波深度 */
        }
        tx[0] = KTH5502_CMD_WRITE_REG;
        tx[1] = (uint8_t)(reg >> 8);
        tx[2] = (uint8_t)reg;
        tx[3] = (uint8_t)(KTH5502_REG_DIG_FLT << 2);
        if (kth5502_bus_xfer(tx, 4U, 0, 0U) != 0U)
        {
            s_kth.flags |= KTH5502_F_DIGFLT_WR;
        }
    }
#endif

    /* 进入 CM 连续测量模式: 0x16 -> Status */
    tx[0] = KTH5502_CMD_CONT_MEAS;
    if (kth5502_bus_xfer(tx, 1U, rx, 1U) != 0U)
    {
        s_kth.status = rx[0];
        if (((rx[0] & KTH5502_ST_FAIL) == 0U) && ((rx[0] & KTH5502_ST_CM) != 0U))
        {
            s_kth.flags |= KTH5502_F_CM;
        }
    }

    if (read_ok == 0U)
    {
        s_kth.flags |= KTH5502_F_NO_RESP;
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
        if (s_kth.det_vote[v] > s_kth.det_vote[best])
        {
            best = v;
        }
    }
    if ((s_kth.det_valid >= (uint8_t)(KTH5502_CRC_DETECT_FRAMES / 2U)) &&
        (s_kth.det_vote[best] >= (uint8_t)(s_kth.det_valid / 2U)))
    {
        s_kth.crc_variant = (int8_t)best;
        s_kth.flags |= KTH5502_F_CRC;
        for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
        {
            if (s_kth.det_vote[v] == s_kth.det_vote[best])
            {
                s_kth.crc_tie_mask = (uint8_t)(s_kth.crc_tie_mask | (uint8_t)(1U << v));
            }
        }
    }
    else
    {
        s_kth.crc_variant = KTH5502_CRC_NONE;
        s_kth.flags |= KTH5502_F_CRC_UNKNOWN;
    }
}

/* -------------------------------------------------------------------------- */
/*  对外接口                                                                    */
/* -------------------------------------------------------------------------- */

void kth5502_init(void)
{
    uint8_t i;

    s_kth.raw = 0U;
    s_kth.valid = 0U;
    s_kth.status = 0U;
    s_kth.consec_err = 0U;
    s_kth.total_err = 0U;
    s_kth.total_ok = 0U;
    s_kth.flags = 0U;
    s_kth.crc_variant = KTH5502_CRC_NONE;
    s_kth.state = (uint8_t)KTH_ST_WAIT_POWER;
    s_kth.powerup_ms = 0U;
    s_kth.det_frames = 0U;
    s_kth.det_valid = 0U;
    s_kth.pend_raw = 0U;
    s_kth.pend_cnt = 0U;
    s_kth.jump_inited = 0U;
    s_kth.crc_tie_mask = 0U;
    for (i = 0U; i < KTH5502_CRC_VARIANT_NUM; i++)
    {
        s_kth.det_vote[i] = 0U;
    }
    kth_crc_tab_init();
}

void kth5502_poll_1ms(void)
{
    uint8_t rx[4];
    uint8_t v;

    switch (s_kth.state)
    {
    case (uint8_t)KTH_ST_WAIT_POWER:
        s_kth.powerup_ms++;
        if (s_kth.powerup_ms >= KTH5502_POWER_UP_MS)
        {
            s_kth.state = (uint8_t)KTH_ST_CONFIG;
        }
        break;

    case (uint8_t)KTH_ST_CONFIG:
        kth_config_chip();
        s_kth.det_frames = 0U;
        s_kth.det_valid = 0U;
        for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
        {
            s_kth.det_vote[v] = 0U;
        }
        s_kth.state = (uint8_t)KTH_ST_CRC_DETECT;
        break;

    case (uint8_t)KTH_ST_CRC_DETECT:
        if ((kth_read_angle_frame(rx) != 0U) && ((rx[0] & KTH5502_ST_FAIL) == 0U))
        {
            s_kth.status = rx[0];
            s_kth.det_valid++;
            for (v = 0U; v < KTH5502_CRC_VARIANT_NUM; v++)
            {
                s_kth.det_vote[v] = (uint8_t)(s_kth.det_vote[v] + kth_crc_match(v, rx));
            }
        }
        s_kth.det_frames++;
        if (s_kth.det_frames >= KTH5502_CRC_DETECT_FRAMES)
        {
            kth_crc_variant_decide();
            s_kth.state = (uint8_t)KTH_ST_RUN;
            s_kth.flags |= KTH5502_F_READY;
        }
        break;

    default:
        break;
    }
}

uint8_t kth5502_sample(void)
{
    uint8_t rx[4];
    uint16_t raw = 0U;

    if (s_kth.state != (uint8_t)KTH_ST_RUN)
    {
        return 0U; /* 未就绪: 总线由主循环初始化流程占用 */
    }
    if (kth_read_angle_frame(rx) == 0U)
    {
        return 0U;
    }
    s_kth.status = rx[0];
    if (kth_check_angle_frame(rx, &raw) != 0U)
    {
        s_kth.raw = raw;
        s_kth.valid = 1U;
        s_kth.consec_err = 0U;
        s_kth.total_ok++;
    }
    else
    {
        s_kth.valid = 0U;
        if (s_kth.consec_err < 0xFFFFU)
        {
            s_kth.consec_err++;
        }
        s_kth.total_err++;
    }
    return 1U;
}

uint8_t kth5502_is_ready(void)
{
    return ((s_kth.flags & KTH5502_F_READY) != 0U) ? 1U : 0U;
}

uint16_t kth5502_get_raw(void)
{
    return s_kth.raw;
}

uint8_t kth5502_is_valid(void)
{
    return s_kth.valid;
}

uint8_t kth5502_get_status(void)
{
    return s_kth.status;
}

uint16_t kth5502_get_consec_err(void)
{
    return s_kth.consec_err;
}

uint32_t kth5502_get_total_err(void)
{
    return s_kth.total_err;
}

uint32_t kth5502_get_total_ok(void)
{
    return s_kth.total_ok;
}

uint8_t kth5502_get_flags(void)
{
    return s_kth.flags;
}

int8_t kth5502_get_crc_variant(void)
{
    return s_kth.crc_variant;
}
