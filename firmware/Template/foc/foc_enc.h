/**
 * \file foc_enc.h
 * \brief 编码器跟踪: 机械角解圈 -> 电角度 -> PLL 转速, 并补偿角度采样的年龄
 *        Encoder tracking: unwrap the mechanical angle, derive the electrical angle and speed,
 *        compensate the age of the angle sample
 * \layer 控制算法层 (foc/), 快环每 PWM 周期执行 | Control Layer (foc/), fast loop
 *
 * 电角度 | Electrical angle: theta_e = wrap(dir * P * theta_enc + offset),  theta_enc = raw / 65536 * 2*pi
 *   dir / P / offset 来自编码器校准 (foc_enc_calib), 校准之前用 foc_config.h 第 3 节的编译期值
 *   转矩为正的机械方向上 theta_e 增大, 所以 n = we * 60 / (2*pi*P), 多圈位置 = dir * (计数位置 - 零点)
 *   | positive torque increases theta_e: speed and position share one sign convention
 * 转速 | Speed: 二阶 PLL 跟踪 "补偿到当前时刻" 的电角度, 输出电角速度 we
 * 年龄补偿 | Age compensation: 芯片每 ENCODER_UPDATE_PERIOD_S 才刷新一次角度, 读到的角度是旧的。
 *   Status.Roll_cnt 变化说明这一帧是刚刷新的, 由此知道角度已经"老"了多久 age; 用
 *   theta_e(now) = theta_e(raw) + we * (age + T_update/2) 补到当前时刻 (匀速下是准确的)
 */
#ifndef FOC_ENC_H
#define FOC_ENC_H

#include <stdint.h>

typedef struct
{
    /* ---- 配置 (foc_enc_init / foc_enc_set_calibration 写) | Configuration ---- */
    float pole_pairs;         /* 极对数 P | Pole pairs */
    float direction;          /* 电角度增大时编码器计数的方向 (+1 / -1) | Count direction */
    float offset_rad;         /* 电角度表达式的 offset [rad] | Electrical zero offset */
    float elec_to_rpm;        /* we [rad/s] -> n [rpm]: 60 / (2*pi*P), 与计数方向无关 | independent of the count direction */
    float half_update_s;      /* 刷新周期的一半 [s] | Half the sensor update period */
    float extra_latency_s;    /* 附加延迟 [s] | Extra latency */
    float sample_period_s;    /* Ts [s] | Sample period */
    float pll_kp;             /* PLL Kp = 2*zeta*wn */
    float pll_ki;             /* PLL Ki = wn^2 */
    volatile uint8_t calibrated; /* 1 = dir / P / offset 可信 (校准过, 或用编译期值) | Angle is trustworthy */

    /* ---- 快环状态与输出 | State & outputs (fast loop) ---- */
    volatile uint16_t raw;           /* 最近一帧原始值 | Latest raw */
    volatile uint8_t valid;          /* 最近一帧有效 | Latest frame valid */
    volatile uint8_t fresh;          /* 1 = 最近一帧是刚刷新的角度 | Latest frame carries a new measurement */
    volatile uint16_t consec_invalid; /* 连续无效帧数 [拍] | Consecutive invalid ticks */
    volatile uint8_t fault;          /* 1 = 连续无效帧达到 ENCODER_FAULT_TICKS | Sensor fault */
    volatile float mech_angle_rad;   /* 编码器机械角 [0, 2pi) | Encoder angle */
    volatile float position_rev;     /* 多圈机械位置 [rev]: 转矩为正的方向为正, 上电 / 清零处为 0 | Multi-turn position */
    volatile float theta_e_rad;      /* 当前时刻的电角度 [0, 2pi), 已补偿年龄 (Park 变换用) | Electrical angle now */
    volatile float omega_e_rad_s;    /* 电角速度 we [rad/s] | Electrical speed */
    volatile float speed_rpm;        /* 机械转速 [rpm], 与 position_rev 同向 | Mechanical speed (same sign convention) */
    volatile float count_rev;        /* 编码器计数方向上的多圈位置 [rev] (编码器校准拟合用) | Multi-turn count position */
    volatile float age_s;            /* 最近一帧角度的年龄 + 半个刷新周期 [s] | Age of the latest sample */
    volatile uint16_t age_ticks;     /* 最近一帧角度已过的拍数 | Age in ticks */

    /* ---- 内部状态 (仅快环) | Internal state (fast loop only) ---- */
    uint16_t raw_prev;
    int32_t turns;      /* 已转过的整圈数 | Whole turns since init */
    int32_t count_acc;  /* 本圈内的原始计数 [-32768, 32768) | Count within the turn */
    float position_zero_rev; /* 位置零点 (计数位置) [rev] | Count position where position_rev is zero */
    float theta_pll;    /* PLL 跟踪角 (已补偿到当前时刻) | Tracked angle */
    uint8_t inited;
    uint8_t roll_prev;  /* 上一帧的 Status.Roll_cnt | Previous roll counter */
} foc_enc_t;

/* 按 foc_config.h 初始化 (编译期校准值; ENCODER_USE_COMPILE_TIME_CALIB = 0 时 calibrated = 0) */
void foc_enc_init(foc_enc_t *enc);

/* 写入校准结果 (编码器校准完成时调用, 也可由应用直接调用) | Apply a calibration */
void foc_enc_set_calibration(foc_enc_t *enc, uint8_t pole_pairs, int8_t direction, float offset_rad);

/* 快环: 每个编码器帧调用一次。valid = 帧有效, roll = Status.Roll_cnt (判断角度是否刚刷新)
 * | Fast loop: one call per encoder frame */
void foc_enc_update(foc_enc_t *enc, uint16_t raw, uint8_t valid, uint8_t roll);

/* 把当前位置记为 0 圈 (多圈位置的零点) | Define the current position as zero */
void foc_enc_reset_position(foc_enc_t *enc);

#endif /* FOC_ENC_H */
