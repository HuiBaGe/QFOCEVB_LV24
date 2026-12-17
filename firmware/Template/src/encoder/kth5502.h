/**
 * \file kth5502.h
 * \brief KTH5502 磁编码器驱动 (昆泰芯微 3D 霍尔角度传感器, SPI 接口)
 *        KTH5502 magnetic angle sensor driver (3D Hall, SPI)
 *
 * 芯片要点 (KTH5502 Datasheet CN V1.3):
 *   - 三线 SPI: SCK / DATA (SDI 与 SDO 内部共用一根线) / SENB (片选, 低有效)
 *   - Mode 3: CPOL=1 (空闲高电平), CPHA=1 (第一个边沿改变数据, 第二个边沿采样)
 *   - 时钟周期 >= 200ns (<= 5MHz), MSB 在前
 *   - MODE 引脚高电平才是 I2C/SPI 模式 (内置 200K 上拉, 悬空即高); 低电平是 AB 正交 / PWM 输出模式
 *   - 上电 20ms + OTP 加载 4ms 之内禁止通信
 *   - 角度 16 位无符号, 0..65535 对应 0..360 度 (机械角)
 *
 * 命令 (数据手册 9.1):
 *   0x60          写寄存器: REG[15:8], REG[7:0], ADDR<<2 -> Status
 *   0x50          读寄存器: ADDR<<2 -> Status, REG[15:8], REG[7:0]
 *   0x16          进入 CM 连续测量模式 -> Status
 *   0x80          退出测量 (空闲) -> Status
 *   0x40 | X      读测量结果 -> Status, Data..., CRC[7:0]  (X bit2=角度 bit3=磁场强度)
 *
 * 读角度帧 (0x44): 主机发 0x44, 芯片回 Status, Angle[15:8], Angle[7:0], CRC[7:0]
 *
 * Status 字节: bit7 = CM (处于连续测量模式), bit4 = Failing (刚才的命令无效), bit3:0 = Roll_cnt
 * (每完成一组测量加 1, 可用来判断角度刷新了几次)
 *
 * CRC 说明:
 *   数据手册只给出 "CRC8/ITU, 未选通的通道补 0", 没有明确 CRC 覆盖哪些字节
 *   (是否含 Status、补 0 的位置)。驱动在上电初始化时读取若干帧, 对几种可能的
 *   覆盖格式逐一比对, 自动识别出正确格式; 若都比对不上则关闭 CRC 校验, 改用
 *   "相邻帧角度跳变过滤" 剔除坏帧, 并置位 KTH5502_F_CRC_UNKNOWN 供上位机查看。
 *
 * 模块划分:
 *   kth5502.c      协议/状态机 (与硬件无关)
 *   kth5502_bus.c  三线 SPI 帧时序 (硬件 SPI0 收 + 软件发命令字节)
 *   驱动状态在全局变量 g_kth5502 里 (调试器 / J-Scope 直接看) | state in g_kth5502
 */
#ifndef KTH5502_H
#define KTH5502_H

#include <stdint.h>

/* ---- 命令字 ---- */
#define KTH5502_CMD_WRITE_REG 0x60U /* 写寄存器: REG[15:8], REG[7:0], ADDR<<2 */
#define KTH5502_CMD_READ_REG 0x50U /* 读寄存器: ADDR<<2 -> Status, REG[15:8], REG[7:0] */
#define KTH5502_CMD_CONT_MEAS 0x16U /* 进入 CM 连续测量模式 -> Status */
#define KTH5502_CMD_EXIT_MEAS 0x80U /* 退出测量, 回空闲 -> Status */
#define KTH5502_CMD_READ_MEAS 0x40U /* 读测量结果 (| X) */
#define KTH5502_X_MAGN 0x08U         /* X bit3: 返回 magnXYplane (2 字节) */
#define KTH5502_X_ANGLE 0x04U        /* X bit2: 返回 AngleXYplane (2 字节) */

/* ---- 寄存器地址 ---- */
#define KTH5502_REG_STATUS 0x06U
#define KTH5502_REG_DIG_FLT 0x1CU /* bit[9:0] CM_measTime (0=连续测量), bit[12:10] digCtrl (越大滤波越深) */

/* ---- Status 字节 ---- */
#define KTH5502_ST_FAIL 0x10U /* bit4: 当前发送的命令无效 */
#define KTH5502_ST_CM 0x80U   /* bit7: 芯片处于 CM 测量模式 */
#define KTH5502_ST_ROLL_MASK 0x0FU /* bit3:0: 每完成一组测量加 1 | measurement roll counter */

/* ---- 驱动状态标志 (flags) ---- */
#define KTH5502_F_READY 0x01U       /* 初始化完成, 周期读数进行中 */
#define KTH5502_F_CM 0x02U          /* 芯片已确认处于连续测量模式 */
#define KTH5502_F_CRC 0x04U         /* CRC 校验使能 (覆盖格式已自动识别) */
#define KTH5502_F_CRC_UNKNOWN 0x08U /* CRC 覆盖格式未能识别, CRC 校验已关闭 (改用跳变过滤) */
#define KTH5502_F_DIGFLT_WR 0x10U   /* DIG_FLT 寄存器已改写为连续测量 */
#define KTH5502_F_NO_RESP 0x20U     /* 初始化期间芯片无应答 (检查接线 / MODE 引脚 / 供电) */
#define KTH5502_F_SPI_OVERRUN 0x40U /* SPI0 接收过载标志曾置位 (帧时序被破坏, 正常运行应为 0) */

/* ---- CRC 覆盖格式 (自动识别结果, crc_variant) ----
 * CRC8/ITU 初值为 0 且不做反射, 因此数据前面的 0x00 不改变 CRC:
 * "只算角度 2 字节" 与 "角度后补两个 0" 结果相同, "status+角度" 与 "status+角度+补 0"
 * 也相同。所以只有下面 4 种互不相同的格式。 */
#define KTH5502_CRC_NONE (-1) /* 未识别, CRC 关闭 */
#define KTH5502_CRC_ANG_PAD 0   /* CRC(angle[2], 0x00, 0x00)          仅数据, 未选通道补 0 在后 */
#define KTH5502_CRC_PAD_ANG 1   /* CRC(0x00, 0x00, angle[2])          仅数据, 未选通道补 0 在前 */
#define KTH5502_CRC_STA_ANG_PAD 2 /* CRC(status, angle[2], 0x00, 0x00)  含 Status, 补 0 在后 */
#define KTH5502_CRC_STA_PAD_ANG 3 /* CRC(status, 0x00, 0x00, angle[2])  含 Status, 补 0 在前 */
#define KTH5502_CRC_VARIANT_NUM 4

/* ---- 可覆盖的配置宏 ---- */
#ifndef KTH5502_POWER_UP_MS
#define KTH5502_POWER_UP_MS 30U /* 上电到首次通信的等待 [ms] (手册: 20ms 上电 + 4ms OTP 加载) */
#endif
#ifndef KTH5502_CFG_DIG_FLT
#define KTH5502_CFG_DIG_FLT 1U /* 1=读改写 DIG_FLT, 把 CM_measTime 清 0 (连续测量, 不休眠) */
#endif
/* digCtrl[12:10]: 0..7 = 覆盖 (越大滤波越深、测量越慢; 0 最浅最快), >7 = 保留出厂滤波深度 */
#ifndef KTH5502_DIG_FILT_CTRL
#define KTH5502_DIG_FILT_CTRL 0xFFU
#endif
#ifndef KTH5502_CRC_DETECT_FRAMES
#define KTH5502_CRC_DETECT_FRAMES 16U /* CRC 覆盖格式识别的采样帧数 (每 1ms 一帧) */
#endif
#ifndef KTH5502_FAULT_CONSEC_ERR
#define KTH5502_FAULT_CONSEC_ERR 32U /* 连续坏帧数达到此值判为编码器故障 (20kHz 下 1.6ms) */
#endif

/* 角度原始值 -> 圈: raw / 65536.0f */
#define KTH5502_RAW_MAX 65536.0f

/* 驱动状态 (全局变量, 调试器直接看; 快环与主循环共享的字段都是单次访问即原子)
 * | Driver state; fields shared by the ISR and the main loop are single-access */
typedef struct
{
    /* ---- 周期读数结果 (快环写, 任意时刻可读) | Latest sample (written by the fast loop) ---- */
    volatile uint16_t raw;        /* 最近一帧有效角度原始值 0..65535 | Last valid angle */
    volatile uint8_t valid;       /* 最近一帧是否有效 | Last frame valid */
    volatile uint8_t status;      /* 最近一帧的 Status 字节 | Last Status byte */
    volatile uint16_t consec_err; /* 连续坏帧数 | Consecutive bad frames */
    volatile uint32_t total_err;  /* 累计坏帧数 | Total bad frames */
    volatile uint32_t total_ok;   /* 累计有效帧数 | Total good frames */
    volatile uint8_t fault;       /* 1 = 连续坏帧达到 KTH5502_FAULT_CONSEC_ERR | Sensor fault flag */

    /* ---- 初始化 / 协议 (主循环在进入 RUN 之前写) | Init & protocol ---- */
    volatile uint8_t flags;      /* KTH5502_F_xxx */
    volatile int8_t crc_variant; /* KTH5502_CRC_xxx */
    volatile uint8_t state;      /* kth_state_t (内部) | Driver state machine */
    uint16_t powerup_ms;
    uint8_t det_frames;
    uint8_t det_valid;
    uint8_t det_vote[KTH5502_CRC_VARIANT_NUM];

    /* 中断访问: 识别阶段得票并列的格式 (转子恰停在角度为 0 等退化位置时无法区分),
     * 位图非 0 表示 crc_variant 暂定, 待角度变化后的第一帧再最终判定 */
    volatile uint8_t crc_tie_mask;

    /* 跳变过滤状态 (仅中断访问) | Jump-filter state (ISR only) */
    uint16_t pend_raw;
    uint8_t pend_cnt;
    uint8_t jump_inited;

    /* ---- 诊断 | Diagnostics ---- */
    volatile uint32_t frame_count;      /* 已执行的读数帧数 | Frames sampled */
    volatile uint32_t frame_cycles;     /* 最近一帧耗时 [内核时钟] | Last frame duration [cycles] */
    volatile uint32_t frame_cycles_max; /* 最长一帧耗时 [内核时钟] | Max frame duration [cycles] */
    volatile uint8_t last_rx[4];        /* 最近一帧的 4 个原始字节 | Raw bytes of the last frame */
    volatile uint16_t dig_flt_reg;      /* 初始化时读回的 DIG_FLT 寄存器 | DIG_FLT read back at init */
    volatile uint8_t status_config;     /* 进入 CM 命令返回的 Status | Status returned by the CM command */
    volatile uint32_t roll_changes;     /* Status.Roll_cnt 发生变化的帧数 (角度刷新次数) | Roll counter changes */
    volatile uint8_t roll_prev;         /* 上一帧的 Roll_cnt | Previous Roll_cnt */
    volatile uint32_t spi_timeouts;     /* SPI 等待超时 (坏帧被丢弃) 的次数, 正常为 0 | SPI wait timeouts */
    volatile uint8_t status_readreg;    /* 初始化时读 DIG_FLT 寄存器返回的 Status | Status of the DIG_FLT read */
    volatile uint8_t status_write_reg;  /* 初始化时写 DIG_FLT 寄存器返回的 Status | Status of the DIG_FLT write */

    uint8_t crc_tab[256]; /* CRC8/ITU 查表表 | CRC8/ITU table */
} kth5502_dev_t;

extern kth5502_dev_t g_kth5502;

/**
 * \brief 周期计数器等总线层依赖的初始化 (由 kth5502_init 调用)。引脚与 SPI0 在板级初始化
 *        | Bus-layer dependencies; pins and SPI0 are set up by the board (zf_evb_l24v1_encoder_init)
 */
void kth5502_bus_init(void);

/**
 * \brief 三线帧传输 (由硬件层 kth5502_bus.c 实现; 总线独占; 整帧关中断, 约 11us)
 * \param tx / ntx   主机发送的命令字节
 * \param rx / nrx   芯片返回的字节 (nrx 可为 0)
 * \return 1=传输完成, 0=SPI 等待超时 (rx 内容无效)
 */
uint8_t kth5502_bus_xfer(const uint8_t *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx);

/* 上电调用一次: 清状态、准备 CRC 表。之后由 kth5502_poll_1ms() 完成芯片配置 */
void kth5502_init(void);

/* 主循环 1ms 调用: 上电延时结束后配置芯片、识别 CRC 格式、进入连续测量模式 */
void kth5502_poll_1ms(void);

/**
 * \brief 读一帧角度 (每个 PWM 周期在电流环中断中调用, 约 11us, 与 ADC 转换并行)
 * \return 1=本次执行了总线传输, 0=未就绪
 */
uint8_t kth5502_sample(void);

/* 芯片是否已配置完成 (此后才允许启动电机) */
uint8_t kth5502_is_ready(void);

/* 1 = 编码器故障: 连续坏帧达到 KTH5502_FAULT_CONSEC_ERR (有效帧到来时自动清除) */
uint8_t kth5502_is_fault(void);

#endif /* KTH5502_H */
