/**
 * \file kth5502.h
 * \brief KTH5502LVPS 磁编码器驱动 (昆泰芯微 3D 霍尔角度传感器, SPI 接口)
 *
 * 芯片要点 (KTH5502 Datasheet CN V1.3):
 *   - 三线半双工 SPI: SCK / DATA (SDI 与 SDO 共用一根线) / SENB (片选, 低有效)
 *   - Mode 3: CPOL=1 (空闲高电平), CPHA=1 (第一个边沿改变数据, 第二个边沿采样)
 *   - 时钟周期 >= 200ns (<= 5MHz), MSB 在前
 *   - MODE 引脚必须为低电平才进入 I2C/SPI 模式 (高电平为 AB/PWM 输出模式)
 *   - 上电 20ms + OTP 加载 4ms 之内禁止通信
 *   - 角度 16 位无符号, 0..65535 对应 0..360 度
 *
 * 命令 (数据手册 9.1):
 *   0x60          写寄存器: REG[15:8], REG[7:0], ADDR<<2
 *   0x50          读寄存器: ADDR<<2 -> Status, REG[15:8], REG[7:0]
 *   0x16          进入 CM 连续测量模式 -> Status
 *   0x40 | X      读测量结果 -> Status, Data..., CRC[7:0]  (X bit3=磁场强度 bit2=角度)
 *
 * 读角度帧 (0x44): 主机发 0x44, 芯片回 Status, Angle[15:8], Angle[7:0], CRC[7:0]
 *
 * CRC 说明:
 *   数据手册只给出 "CRC8/ITU, 未选通的通道补 0", 没有明确 CRC 覆盖哪些字节
 *   (是否含 Status、补 0 的位置)。驱动在上电初始化时读取若干帧, 对几种可能的
 *   覆盖格式逐一比对, 自动识别出正确格式; 若都比对不上则关闭 CRC 校验, 改用
 *   "相邻帧角度跳变过滤" 剔除坏帧, 并置位 KTH5502_F_CRC_UNKNOWN 供上位机查看。
 *
 * 模块划分:
 *   kth5502.c      协议/状态机 (与硬件无关, 可在主机上做单元测试)
 *   kth5502_bus.c  三线 GPIO 时序 (GD32), 实现 kth5502_bus_xfer()
 */
#ifndef KTH5502_H
#define KTH5502_H

#include <stdint.h>

/* ---- 命令字 ---- */
#define KTH5502_CMD_WRITE_REG 0x60U /* 写寄存器: REG[15:8], REG[7:0], ADDR<<2 */
#define KTH5502_CMD_READ_REG  0x50U /* 读寄存器: ADDR<<2 -> Status, REG[15:8], REG[7:0] */
#define KTH5502_CMD_CONT_MEAS 0x16U /* 进入 CM 连续测量模式 -> Status */
#define KTH5502_CMD_READ_MEAS 0x40U /* 读测量结果 (| X) */
#define KTH5502_X_MAGN        0x08U /* X bit3: 返回 magnXYplane (2 字节) */
#define KTH5502_X_ANGLE       0x04U /* X bit2: 返回 AngleXYplane (2 字节) */

/* ---- 寄存器地址 ---- */
#define KTH5502_REG_STATUS 0x06U
#define KTH5502_REG_DIG_FLT 0x1CU /* bit[9:0] CM_measTime (0=连续测量), bit[12:10] digCtrl (越大滤波越深) */

/* ---- Status 字节 ---- */
#define KTH5502_ST_FAIL 0x10U /* bit4: 当前发送的命令无效 */
#define KTH5502_ST_CM   0x80U /* bit7: 芯片处于 CM 测量模式 */

/* ---- 驱动状态标志 (kth5502_get_flags) ---- */
#define KTH5502_F_READY       0x01U /* 初始化完成, 周期读数进行中 */
#define KTH5502_F_CM          0x02U /* 芯片已确认处于连续测量模式 */
#define KTH5502_F_CRC         0x04U /* CRC 校验使能 (覆盖格式已自动识别) */
#define KTH5502_F_CRC_UNKNOWN 0x08U /* CRC 覆盖格式未能识别, CRC 校验已关闭 (改用跳变过滤) */
#define KTH5502_F_DIGFLT_WR   0x10U /* DIG_FLT 寄存器已改写为连续测量 */
#define KTH5502_F_NO_RESP     0x20U /* 初始化期间芯片无应答 (检查接线/MODE 引脚/供电) */

/* ---- CRC 覆盖格式 (自动识别结果, kth5502_get_crc_variant) ----
 * CRC8/ITU 初值为 0 且不做反射, 因此数据前面的 0x00 不改变 CRC:
 * "只算角度 2 字节" 与 "角度后补两个 0" 结果相同, "status+角度" 与 "status+角度+补 0"
 * 也相同。所以只有下面 4 种互不相同的格式。 */
#define KTH5502_CRC_NONE        (-1) /* 未识别, CRC 关闭 */
#define KTH5502_CRC_ANG_PAD     0   /* CRC(angle[2], 0x00, 0x00)          仅数据, 未选通道补 0 在后 */
#define KTH5502_CRC_PAD_ANG     1   /* CRC(0x00, 0x00, angle[2])          仅数据, 未选通道补 0 在前 */
#define KTH5502_CRC_STA_ANG_PAD 2   /* CRC(status, angle[2], 0x00, 0x00)  含 Status, 补 0 在后 */
#define KTH5502_CRC_STA_PAD_ANG 3   /* CRC(status, 0x00, 0x00, angle[2])  含 Status, 补 0 在前 */
#define KTH5502_CRC_VARIANT_NUM 4

/* ---- 可覆盖的配置宏 ---- */
#ifndef KTH5502_POWER_UP_MS
#define KTH5502_POWER_UP_MS 30U /* 上电到首次通信的等待 [ms] (手册: 20ms 上电 + 4ms OTP 加载) */
#endif
#ifndef KTH5502_CFG_DIG_FLT
#define KTH5502_CFG_DIG_FLT 1U /* 1=读改写 DIG_FLT, 把 CM_measTime 清 0 (连续测量, 不休眠) */
#endif
#ifndef KTH5502_DIG_FILT_CTRL
#define KTH5502_DIG_FILT_CTRL 0xFFU /* digCtrl[12:10]: 0xFF=保留出厂滤波深度, 0..7=覆盖 (0 最浅最快) */
#endif
#ifndef KTH5502_CRC_DETECT_FRAMES
#define KTH5502_CRC_DETECT_FRAMES 16U /* CRC 覆盖格式识别的采样帧数 (每 1ms 一帧) */
#endif
#ifndef KTH5502_FAULT_CONSEC_ERR
#define KTH5502_FAULT_CONSEC_ERR 32U /* 连续坏帧数达到此值判为编码器故障 (20kHz 下 1.6ms) */
#endif

/* 角度原始值 -> 圈: raw / 65536.0f */
#define KTH5502_RAW_MAX 65536.0f

/**
 * \brief 三线总线引脚初始化 (由硬件层 kth5502_bus.c 实现, 板级初始化时调用)
 */
void kth5502_bus_init(void);

/**
 * \brief 三线半双工传输 (由硬件层 kth5502_bus.c 实现)
 * \param tx / ntx   主机发送的字节
 * \param rx / nrx   芯片返回的字节 (nrx 可为 0)
 * \return 1=传输已执行, 0=总线不可用
 */
uint8_t kth5502_bus_xfer(const uint8_t *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx);

/* 上电调用一次: 清状态、准备 CRC 表。之后由 kth5502_poll_1ms() 完成芯片配置 */
void kth5502_init(void);

/* 主循环 1ms 调用: 上电延时结束后配置芯片、识别 CRC 格式、进入连续测量模式 */
void kth5502_poll_1ms(void);

/**
 * \brief 读一帧角度 (每 PWM 周期在电流环中断中调用)
 * \return 1=本次执行了总线传输 (耗时可覆盖 ADC 转换), 0=未就绪/未传输
 */
uint8_t kth5502_sample(void);

/* 芯片是否已配置完成 (此后才允许启动电机) */
uint8_t kth5502_is_ready(void);

/* 最近一帧有效角度原始值 0..65535 (0..360 度) */
uint16_t kth5502_get_raw(void);

/* 最近一帧是否有效 */
uint8_t kth5502_is_valid(void);

/* 最近一帧的 Status 字节 */
uint8_t kth5502_get_status(void);

/* 连续坏帧数 (任一有效帧清零) */
uint16_t kth5502_get_consec_err(void);

/* 累计坏帧数 / 累计有效帧数 */
uint32_t kth5502_get_total_err(void);
uint32_t kth5502_get_total_ok(void);

/* 驱动状态标志 KTH5502_F_xxx */
uint8_t kth5502_get_flags(void);

/* CRC 覆盖格式 KTH5502_CRC_xxx */
int8_t kth5502_get_crc_variant(void);

#endif /* KTH5502_H */
