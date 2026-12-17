/**
 * \file foc_enc_calib.h
 * \brief 编码器校准: 电角度零位 / 计数方向 / 极对数 (小电流拖动转子)
 *        Encoder calibration: electrical zero offset, count direction and pole pairs
 * \layer 控制算法层 (foc/), 由 motor_ctrl 在 ENC_CALIB 状态调用 | Control Layer (foc/)
 *
 * 原理 | Principle: 电流矢量角 = 命令电角度 theta_cmd。转子上作用 T = Kt * I * sin(theta_e - theta_cmd),
 *   小电流下转子跟着电流矢量走 (负载只有摩擦 / 齿槽), 所以 "命令电角度 ~ 编码器机械角" 是一条直线:
 *   theta_cmd = dir * P * theta_m + c, 斜率 = dir * P
 *
 * 流程 (转子须能自由转动) | Sequence (the rotor must be free to move):
 *   ALIGN        电角度 0 处通 Id 把转子拉到零位附近, 保持 ENC_CALIB_ALIGN_MS
 *   PRE_OUT       电流矢量慢速正向离开零位一点 (越过 0 -> +OVERSHOOT)
 *   PRE_BACK      再反向回到 0 (从正的一侧逼近零位), 稳定后记 raw_a
 *   ROTATE_FWD    电流矢量加速到拖动速度正转, 直到转子走满一圈机械; 每 1ms 记一点
 *                 (x = 编码器计数角 enc->count_rev, y = 命令电角度), 最小二乘拟合 y = k*x + c: k = dir * P
 *                 整圈、后半圈各拟合一次, 两者取整后必须一致 (防失步)
 *   ROTATE_BACK   按减速曲线反向拖回, 停在零位另一侧 (0 -> -OVERSHOOT)
 *   ROTATE_RETURN 慢速正向回到 0 (从负的一侧逼近零位)
 *   SETTLE        稳定后记 raw_b; offset 取两次读数的平均 (两次逼近方向相反, 摩擦 / 齿槽造成的停点偏差抵消)
 *   DONE / FAIL   结果留在结构体里 (RAM): pole_pairs / direction / offset_rad / valid
 *
 * theta_e = wrap(dir * P * theta_m + offset),  theta_m = raw / 65536 * 2*pi
 */
#ifndef FOC_ENC_CALIB_H
#define FOC_ENC_CALIB_H

#include <stdint.h>
#include "foc_enc.h"

typedef enum
{
    FOC_ENC_CALIB_IDLE = 0,
    FOC_ENC_CALIB_ALIGN = 1,          /* 零位粗定位并保持 | Align to the electrical zero, hold */
    FOC_ENC_CALIB_PRE_OUT = 2,        /* 正向离开零位一点 | Move forward a little past the zero */
    FOC_ENC_CALIB_PRE_BACK = 3,       /* 反向回到零位, 记 raw_a | Back to zero (from above), record raw_a */
    FOC_ENC_CALIB_ROTATE_FWD = 4,     /* 正向拖动一圈 | Drag one mechanical turn forward */
    FOC_ENC_CALIB_ROTATE_BACK = 5,    /* 减速曲线拖回零位另一侧 | Drag back with a braking profile */
    FOC_ENC_CALIB_ROTATE_RETURN = 6,  /* 慢速回到零位, 记 raw_b | Creep forward to zero, record raw_b */
    FOC_ENC_CALIB_SETTLE = 7,         /* 回零稳定 | Settle at zero */
    FOC_ENC_CALIB_DONE = 20,          /* 完成, valid = 1 | Finished */
    FOC_ENC_CALIB_FAIL = 21           /* 失败, 见 fault | Failed */
} foc_enc_calib_state_t;

/* 失败原因 | Failure reasons */
#define FOC_ENC_CALIB_FAULT_NONE 0
#define FOC_ENC_CALIB_FAULT_NO_MOVE 1  /* 命令转了几个电角度转子没动 (电流太小 / 编码器无读数) */
#define FOC_ENC_CALIB_FAULT_NO_TURN 2  /* 转了很多电角度仍没走满一圈机械 */
#define FOC_ENC_CALIB_FAULT_BAD_FIT 3  /* 拟合不一致: 失步, 或极对数超出范围 */
#define FOC_ENC_CALIB_FAULT_TIMEOUT 4  /* 超时 */
#define FOC_ENC_CALIB_FAULT_ABORTED 5  /* 被中止 (故障 / 指令) */

typedef struct
{
    /* ---- 结果 (DONE 后有效) | Result (valid after DONE) ---- */
    volatile uint8_t state;      /* foc_enc_calib_state_t | State */
    volatile uint8_t fault;      /* FOC_ENC_CALIB_FAULT_xxx | Failure reason */
    volatile uint8_t valid;      /* 1 = pole_pairs / direction / offset_rad 可用 | Result valid */
    volatile uint8_t pole_pairs; /* 极对数 P | Pole pairs */
    volatile int8_t direction;   /* 计数方向 dir (+1 / -1) | Count direction */
    volatile float offset_rad;   /* 电角度 offset [rad] | Electrical zero offset */
    volatile uint16_t raw_zero_a;  /* 从正侧逼近时零位的编码器读数 | Raw at zero, approached from above */
    volatile uint16_t raw_zero_b;  /* 从负侧逼近时零位的编码器读数 | Raw at zero, approached from below */
    volatile float slope;        /* 整圈拟合斜率 (应接近 dir*P) | Fit slope of the whole turn */
    volatile float slope_half;   /* 后半圈拟合斜率 (应与整圈一致) | Fit slope of the second half */

    /* ---- 快环输出 (motor_ctrl 用) | Fast-loop outputs (used by motor_ctrl) ---- */
    volatile float theta_cmd; /* 电流矢量角 (电角度, 不归一化) [rad] | Current-vector angle */
    volatile float id_ref;    /* d 轴电流给定 [A] | d-axis current reference */

    /* ---- 快环内部 | Fast-loop internal state ---- */
    float speed_cmd;      /* 当前拖动电角速度 [rad/s] | Current drag speed */
    float pos_start_rev;  /* 开始拖动时的机械位置 [rev] | Position when the drag started */
    uint8_t decim;        /* 拟合采样的分频计数 | Fit sample decimation counter */
    uint8_t half_started; /* 后半圈采样已开始 | Second-half sampling started */

    /* 最小二乘累加 (x 编码器机械角 [rad], y 命令电角度 [rad]); 整圈与后半圈各一组
     * | Least-squares accumulators: whole turn and second half */
    uint32_t n_all;
    uint32_t n_half;
    float sx_all, sy_all, sxx_all, sxy_all;
    float sx_half, sy_half, sxx_half, sxy_half;

    /* ---- 慢环内部 | Slow-loop internal state ---- */
    uint32_t time_ms;      /* 本次校准已用时间 [ms] | Elapsed time */
    uint16_t phase_ms;     /* 当前阶段已用时间 [ms] | Time in the current phase */
    uint8_t at_target;     /* 慢速移动已到目标角, 正在等转子稳定 | Target reached, waiting for the rotor */
} foc_enc_calib_t;

void foc_enc_calib_init(foc_enc_calib_t *calib);
uint8_t foc_enc_calib_start(foc_enc_calib_t *calib, const foc_enc_t *enc); /* 仅 IDLE / DONE / FAIL, 成功返回 1 | Start */
uint8_t foc_enc_calib_is_active(const foc_enc_calib_t *calib);             /* 1 = 正在校准 | Running */
void foc_enc_calib_stop(foc_enc_calib_t *calib);                           /* 中止 (结果保留) | Abort, keep the old result */

/* 快环: 推进电流矢量角与电流给定 (motor_ctrl 在 ENC_CALIB 态调用) | Fast loop */
void foc_enc_calib_isr(foc_enc_calib_t *calib, const foc_enc_t *enc);

/* 慢环: 阶段推进、拟合与判定; abort 非 0 时立即失败 | Slow loop: phases, fit and verdict */
void foc_enc_calib_task_1ms(foc_enc_calib_t *calib, const foc_enc_t *enc, uint8_t abort);

#endif /* FOC_ENC_CALIB_H */
