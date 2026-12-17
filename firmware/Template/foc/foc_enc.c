/**
 * \file foc_enc.c
 * \brief 编码器跟踪实现: 机械角解圈 / 多圈位置 / 电角度 / 二阶 PLL 转速 / 角度年龄补偿
 *        Encoder tracking: unwrap, multi-turn position, electrical angle, type-2 speed PLL,
 *        age compensation
 * \layer 控制算法层 (foc/), 快环每 PWM 周期调用 | Control Layer (foc/), fast loop
 */
#include <string.h>
#include "foc_enc.h"
#include "foc_math.h"
#include "foc_config.h"

/* PLL 的电角速度限幅: 最高转速对应电角速度的 2 倍 | Speed clamp of the PLL */
static float foc_enc_speed_limit(float pole_pairs)
{
    return 2.0f * FOC_TWO_PI * ((float)SPEED_MAX_RPM * pole_pairs / 60.0f);
}

void foc_enc_init(foc_enc_t *enc)
{
    memset((void *)enc, 0, sizeof(foc_enc_t));
    enc->sample_period_s = (float)CONTROL_PWM_PERIOD_S;
    enc->half_update_s = 0.5f * ENCODER_UPDATE_PERIOD_S;
    enc->extra_latency_s = ENCODER_EXTRA_LATENCY_S;
    enc->pll_kp = 2.0f * ENCODER_PLL_DAMPING_RATIO * ENCODER_PLL_NATURAL_FREQ_RAD_PER_S;
    enc->pll_ki = ENCODER_PLL_NATURAL_FREQ_RAD_PER_S * ENCODER_PLL_NATURAL_FREQ_RAD_PER_S;
    foc_enc_set_calibration(enc, (uint8_t)MOTOR_POLE_PAIRS, (int8_t)ENCODER_DIRECTION, (float)ENCODER_OFFSET_RAD);
#if (ENCODER_USE_COMPILE_TIME_CALIB == 0)
    enc->calibrated = 0U; /* 必须先做编码器校准 | an encoder calibration is required first */
#endif
}

void foc_enc_set_calibration(foc_enc_t *enc, uint8_t pole_pairs, int8_t direction, float offset_rad)
{
    const float dir = (direction < 0) ? -1.0f : 1.0f;

    enc->pole_pairs = (float)pole_pairs;
    enc->direction = dir;
    enc->offset_rad = foc_wrap_2pi(offset_rad);
    /* 机械转速与计数方向无关: theta_enc = dir*theta_m + c, theta_e = dir*P*theta_enc + off = P*theta_m + const,
     * 所以 we = P * wm | The mechanical speed does not depend on the count direction: we = P * wm */
    enc->elec_to_rpm = 60.0f / (FOC_TWO_PI * (float)pole_pairs);
    enc->calibrated = 1U;

    if (enc->inited != 0U)
    {
        /* 换了一套校准值, 旧的 PLL 跟踪状态 (按旧极对数 / 方向算的角度和转速) 没有意义了:
         * 按新标定把跟踪角重新对到当前读数, 转速从 0 重新建立 (调用时转子静止)
         * | Re-seed the PLL with the new calibration; the speed restarts from zero (called at rest) */
        const float mech = ((float)enc->raw / ENCODER_RAW_MAX) * FOC_TWO_PI;

        enc->omega_e_rad_s = 0.0f;
        enc->speed_rpm = 0.0f;
        enc->theta_pll = foc_wrap_2pi((dir * (float)pole_pairs * mech) + enc->offset_rad);
        enc->theta_e_rad = enc->theta_pll;
    }
}

void foc_enc_reset_position(foc_enc_t *enc)
{
    /* 零点 = 当前的计数位置 (圈) | The zero is the current count position */
    enc->position_zero_rev = enc->count_rev;
}

void foc_enc_update(foc_enc_t *enc, uint16_t raw, uint8_t valid, uint8_t roll)
{
    const float ts = enc->sample_period_s;
    const float speed_limit = foc_enc_speed_limit(enc->pole_pairs);
    float mech;
    float target;
    float err;

    if ((valid == 0U) || (enc->fault != 0U))
    {
        /* 坏帧 (或故障已锁存): 电角度按上一拍转速外推, 不更新 PLL。收到过有效帧之后连续坏帧太多判故障,
         * 故障由 motor_ctrl_clear_fault 清除。上电后还没收到过有效帧 (驱动未就绪) 不计故障
         * | Bad frame (or fault latched): coast with the last speed; a long gap after the first
         * valid frame is a fault (cleared by motor_ctrl_clear_fault). No valid frame yet: not a fault */
        if (valid != 0U)
        {
            enc->consec_invalid = 0U;
        }
        else if ((enc->inited != 0U) && (enc->consec_invalid < 0xFFFFU))
        {
            enc->consec_invalid++;
            if (enc->consec_invalid >= ENCODER_FAULT_TICKS)
            {
                enc->fault = 1U;
            }
        }
        enc->valid = valid;
        enc->fresh = 0U;
        enc->age_ticks++;
        enc->age_s = ((float)enc->age_ticks * ts) + enc->half_update_s + enc->extra_latency_s;
        enc->theta_pll = foc_wrap_2pi(enc->theta_pll + enc->omega_e_rad_s * ts);
        enc->theta_e_rad = enc->theta_pll;
        return;
    }
    enc->valid = 1U;
    enc->fresh = 0U;
    enc->consec_invalid = 0U;

    /* 1) 机械角解圈: 相邻两帧的差按 16 位有符号数处理 (每拍不超过半圈, 即 10000 rev/s)。
     *    count_rev 是编码器计数方向上的多圈位置 (增 / 减计数未定), 机械位置要再乘计数方向
     *    | Unwrap: the per-tick difference is taken as a signed 16-bit value; count_rev follows the
     *    count direction, the mechanical position is signed by it */
    if (enc->inited == 0U)
    {
        /* 首个有效帧 (上电, 或编码器故障清除之后): 不与之前的读数相比较; 多圈位置从故障前的显示值
         * 接着计 (故障期间转过的圈数无从得知, 做位置控制时应重新定零)
         * | First valid frame: no jump against the old reading; the position continues from its last value */
        enc->position_zero_rev = -enc->direction * enc->position_rev;
        enc->raw_prev = raw;
        enc->count_acc = 0;
        enc->turns = 0;
        enc->roll_prev = roll;
        enc->age_ticks = (uint16_t)((2.0f * enc->half_update_s) / ts);
        enc->inited = 1U;
    }
    else
    {
        enc->count_acc += (int32_t)(int16_t)(raw - enc->raw_prev);
        enc->raw_prev = raw;
        while (enc->count_acc >= 32768)
        {
            enc->turns++;
            enc->count_acc -= 65536;
        }
        while (enc->count_acc < -32768)
        {
            enc->turns--;
            enc->count_acc += 65536;
        }
    }
    enc->raw = raw;
    mech = ((float)raw / ENCODER_RAW_MAX) * FOC_TWO_PI;
    enc->mech_angle_rad = mech;
    enc->count_rev = ((float)enc->turns + ((float)enc->count_acc / ENCODER_RAW_MAX));
    enc->position_rev = enc->direction * (enc->count_rev - enc->position_zero_rev);

    /* 2) 角度年龄: Roll_cnt 变了说明这一帧是刚测的; 否则每拍加 1
     *    | Age of the sample: a new Roll_cnt means a fresh measurement */
#if (ENCODER_UPDATE_AGE_TRACK_ENABLE != 0)
    if (roll != enc->roll_prev)
    {
        enc->roll_prev = roll;
        enc->age_ticks = 0U;
        enc->fresh = 1U;
    }
    else if (enc->age_ticks < 0xFFFFU)
    {
        enc->age_ticks++;
    }
#else
    (void)roll;
    enc->age_ticks = (uint16_t)((2.0f * enc->half_update_s) / ts);
#endif
    enc->age_s = ((float)enc->age_ticks * ts) + enc->half_update_s + enc->extra_latency_s;

    /* 3) 补偿到当前时刻的电角度, 二阶 PLL 跟踪它
     *    theta_e(now) = theta_e(raw) + we * age,   err = wrap(theta_e(now) - theta_pll)
     *    we += Ki*Ts*err,  theta_pll = wrap(theta_pll + (we + Kp*err)*Ts)
     *    | Electrical angle advanced to "now", tracked by the type-2 PLL */
    target = foc_wrap_2pi(enc->direction * enc->pole_pairs * mech + enc->offset_rad + enc->omega_e_rad_s * enc->age_s);
    err = foc_wrap_plus_minus_pi(target - enc->theta_pll);
    enc->omega_e_rad_s = foc_clamp(enc->omega_e_rad_s + enc->pll_ki * ts * err, -speed_limit, speed_limit);
    enc->theta_pll = foc_wrap_2pi(enc->theta_pll + (enc->omega_e_rad_s + enc->pll_kp * err) * ts);
    enc->theta_e_rad = enc->theta_pll;
    enc->speed_rpm = enc->omega_e_rad_s * enc->elec_to_rpm;
}
