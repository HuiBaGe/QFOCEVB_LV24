/**
 * \file foc_enc_calib.c
 * \brief 编码器校准实现: 零位 -> 拖动一圈拟合极对数与方向 -> 两个方向逼近零位取平均 -> 零位 offset
 *        Encoder calibration: align, drag a turn to fit pole pairs & direction, approach the zero from
 *        both sides and average, zero offset
 * \layer 控制算法层 (foc/), 由 motor_ctrl 调用 | Control Layer (foc/)
 *
 * 并发规则 | Concurrency: 快环推进电流矢量角并采样, 慢环做阶段判定与拟合; 共享的只有单字节状态号。
 */
#include <math.h>
#include <string.h>
#include "foc_enc_calib.h"
#include "foc_math.h"
#include "foc_config.h"

#define FOC_ENC_CALIB_CURRENT_RAMP_A_PER_S (500.0f) /* 电流给定斜率 [A/s] | Current reference slope */
#define FOC_ENC_CALIB_FIT_DECIM (20u)               /* 拟合采样分频: 20 拍 = 1ms | Fit sample rate */
#define FOC_ENC_CALIB_FIT_MIN_SAMPLES (50u)         /* 有效拟合的最少采样点 | Minimum samples for a fit */
#define FOC_ENC_CALIB_SLOPE_TOL (0.3f)              /* 斜率与整数极对数的容差 | Slope must round cleanly */
#define FOC_ENC_CALIB_BRAKE_MARGIN_RAD (0.05f)      /* 提前一点点开始刹车, 避免冲过头 [rad] | Brake margin */
#define FOC_ENC_CALIB_OVERSHOOT_RAD (0.35f)         /* 越过零位的角度 [rad] (20 度电角度) | Overshoot past the zero */
#define FOC_ENC_CALIB_CREEP_SPEED_RAD_PER_S (ENC_CALIB_ELEC_SPEED_RAD_PER_S / 4.0f) /* 慢速移动速度 [rad/s] | Creep speed */
#define FOC_ENC_CALIB_SETTLE_SHORT_MS (100u)        /* 慢速到位后等转子稳定的时间 [ms] | Short settle time */

static float foc_enc_calib_ramp(float current, float target, float step)
{
    if (current < target)
    {
        current += step;
        if (current > target)
        {
            current = target;
        }
    }
    else
    {
        current -= step;
        if (current < target)
        {
            current = target;
        }
    }
    return current;
}

/* 慢速恒速把电流矢量移到目标角, 到了停住 (速度低, 一步停下的偏差很小) | Slow constant-speed move to a target */
static void foc_enc_calib_move_to(foc_enc_calib_t *calib, float target, float ts)
{
    const float step = ENC_CALIB_ELEC_ACCEL_RAD_PER_S2 * ts;
    const float speed_target = (target > calib->theta_cmd) ? FOC_ENC_CALIB_CREEP_SPEED_RAD_PER_S
                                                           : -FOC_ENC_CALIB_CREEP_SPEED_RAD_PER_S;

    calib->speed_cmd = foc_enc_calib_ramp(calib->speed_cmd, speed_target, step);
    calib->theta_cmd += calib->speed_cmd * ts;
    if ((speed_target > 0.0f) ? (calib->theta_cmd >= target) : (calib->theta_cmd <= target))
    {
        calib->theta_cmd = target;
        calib->speed_cmd = 0.0f;
    }
}

/* 最小二乘斜率 = (n*Sxy - Sx*Sy) / (n*Sxx - Sx*Sx) | Least-squares slope */
static float foc_enc_calib_fit(uint32_t n, float sx, float sy, float sxx, float sxy)
{
    const float fn = (float)n;
    const float denominator = (fn * sxx) - (sx * sx);

    if ((n < FOC_ENC_CALIB_FIT_MIN_SAMPLES) || (denominator <= 0.0f))
    {
        return 0.0f;
    }
    return ((fn * sxy) - (sx * sy)) / denominator;
}

/* 零位 offset: theta_e = dir*P*theta_m + offset 在电角度 0 处成立 | Offset for a raw reading at the zero */
static float foc_enc_calib_offset(float pole_pairs, float direction, uint16_t raw)
{
    const float mech = ((float)raw / ENCODER_RAW_MAX) * FOC_TWO_PI;

    return foc_wrap_2pi(-direction * pole_pairs * mech);
}

void foc_enc_calib_init(foc_enc_calib_t *calib)
{
    memset((void *)calib, 0, sizeof(foc_enc_calib_t));
}

uint8_t foc_enc_calib_is_active(const foc_enc_calib_t *calib)
{
    return ((calib->state != (uint8_t)FOC_ENC_CALIB_IDLE) && (calib->state != (uint8_t)FOC_ENC_CALIB_DONE) &&
            (calib->state != (uint8_t)FOC_ENC_CALIB_FAIL))
               ? 1U
               : 0U;
}

void foc_enc_calib_stop(foc_enc_calib_t *calib)
{
    if (foc_enc_calib_is_active(calib) != 0U)
    {
        calib->fault = FOC_ENC_CALIB_FAULT_ABORTED;
        calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
    }
}

uint8_t foc_enc_calib_start(foc_enc_calib_t *calib, const foc_enc_t *enc)
{
    if (foc_enc_calib_is_active(calib) != 0U)
    {
        return 0U;
    }
    if ((enc->valid == 0U) || (enc->inited == 0U) || (enc->fault != 0U))
    {
        return 0U; /* 编码器没有读数就无法校准 | No encoder reading, no calibration */
    }
    calib->fault = FOC_ENC_CALIB_FAULT_NONE;
    calib->theta_cmd = 0.0f;
    calib->speed_cmd = 0.0f;
    calib->id_ref = 0.0f;
    calib->pos_start_rev = enc->count_rev;
    calib->decim = 0U;
    calib->half_started = 0U;
    calib->n_all = 0U;
    calib->n_half = 0U;
    calib->sx_all = 0.0f;
    calib->sy_all = 0.0f;
    calib->sxx_all = 0.0f;
    calib->sxy_all = 0.0f;
    calib->sx_half = 0.0f;
    calib->sy_half = 0.0f;
    calib->sxx_half = 0.0f;
    calib->sxy_half = 0.0f;
    calib->time_ms = 0U;
    calib->phase_ms = 0U;
    calib->at_target = 0U;
    calib->state = (uint8_t)FOC_ENC_CALIB_ALIGN;
    return 1U;
}

void foc_enc_calib_isr(foc_enc_calib_t *calib, const foc_enc_t *enc)
{
    const float ts = enc->sample_period_s;
    const float current_step = FOC_ENC_CALIB_CURRENT_RAMP_A_PER_S * ts;

    switch (calib->state)
    {
    case (uint8_t)FOC_ENC_CALIB_ALIGN:
    case (uint8_t)FOC_ENC_CALIB_SETTLE:
        calib->theta_cmd = 0.0f;
        calib->speed_cmd = 0.0f;
        break;

    case (uint8_t)FOC_ENC_CALIB_PRE_OUT:
        foc_enc_calib_move_to(calib, FOC_ENC_CALIB_OVERSHOOT_RAD, ts);
        break;

    case (uint8_t)FOC_ENC_CALIB_PRE_BACK:
    case (uint8_t)FOC_ENC_CALIB_ROTATE_RETURN:
        foc_enc_calib_move_to(calib, 0.0f, ts);
        break;

    case (uint8_t)FOC_ENC_CALIB_ROTATE_FWD:
    {
        /* 匀加速到拖动速度, 电流矢量角积分; 每 1ms 记一个拟合点
         * | Accelerate to the drag speed and integrate the current-vector angle */
        calib->speed_cmd = foc_enc_calib_ramp(calib->speed_cmd, ENC_CALIB_ELEC_SPEED_RAD_PER_S,
                                              ENC_CALIB_ELEC_ACCEL_RAD_PER_S2 * ts);
        calib->theta_cmd += calib->speed_cmd * ts;
        if (++calib->decim >= FOC_ENC_CALIB_FIT_DECIM)
        {
            const float x = (enc->count_rev - calib->pos_start_rev) * FOC_TWO_PI; /* 编码器机械角 [rad] | Encoder angle */
            const float y = calib->theta_cmd;                                         /* 命令电角度 [rad] */

            calib->decim = 0U;
            calib->n_all++;
            calib->sx_all += x;
            calib->sy_all += y;
            calib->sxx_all += x * x;
            calib->sxy_all += x * y;
            /* 后半圈从走过半圈机械角开始 (编码器计数方向可能相反, 按距离算)
             * | Second-half samples start after half a mechanical turn (either count direction) */
            if ((calib->half_started == 0U) && (fabsf(x) >= FOC_PI))
            {
                calib->half_started = 1U;
            }
            if (calib->half_started != 0U)
            {
                calib->n_half++;
                calib->sx_half += x;
                calib->sy_half += y;
                calib->sxx_half += x * x;
                calib->sxy_half += x * y;
            }
        }
        break;
    }

    case (uint8_t)FOC_ENC_CALIB_ROTATE_BACK:
    {
        /* 反向拖回: 剩余角度越小速度越低 (v^2 = 2*a*x), 平稳停在 -OVERSHOOT (越过零位一点)
         * | Drag back with a braking profile, stopping just past the zero */
        float speed_target = sqrtf(2.0f * ENC_CALIB_ELEC_ACCEL_RAD_PER_S2 *
                                   (calib->theta_cmd + FOC_ENC_CALIB_OVERSHOOT_RAD - FOC_ENC_CALIB_BRAKE_MARGIN_RAD));

        if ((speed_target < 0.0f) || (calib->theta_cmd <= -FOC_ENC_CALIB_OVERSHOOT_RAD))
        {
            speed_target = 0.0f;
        }
        else if (speed_target > ENC_CALIB_ELEC_SPEED_RAD_PER_S)
        {
            speed_target = ENC_CALIB_ELEC_SPEED_RAD_PER_S;
        }
        calib->speed_cmd = foc_enc_calib_ramp(calib->speed_cmd, -speed_target,
                                              ENC_CALIB_ELEC_ACCEL_RAD_PER_S2 * ts);
        calib->theta_cmd += calib->speed_cmd * ts;
        if (calib->theta_cmd <= -FOC_ENC_CALIB_OVERSHOOT_RAD)
        {
            calib->theta_cmd = -FOC_ENC_CALIB_OVERSHOOT_RAD;
            calib->speed_cmd = 0.0f;
        }
        break;
    }

    default:
        break;
    }

    calib->id_ref = foc_enc_calib_ramp(calib->id_ref, ENC_CALIB_CURRENT_A, current_step);
}

void foc_enc_calib_task_1ms(foc_enc_calib_t *calib, const foc_enc_t *enc, uint8_t abort)
{
    if (foc_enc_calib_is_active(calib) == 0U)
    {
        return;
    }
    calib->time_ms++;
    calib->phase_ms++;

    if ((abort != 0U) || (enc->fault != 0U))
    {
        calib->fault = FOC_ENC_CALIB_FAULT_ABORTED;
        calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
        return;
    }
    if (calib->time_ms >= ENC_CALIB_TIMEOUT_MS)
    {
        calib->fault = FOC_ENC_CALIB_FAULT_TIMEOUT;
        calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
        return;
    }

    switch (calib->state)
    {
    case (uint8_t)FOC_ENC_CALIB_ALIGN:
        if (calib->phase_ms >= ENC_CALIB_ALIGN_MS)
        {
            calib->phase_ms = 0U;
            calib->state = (uint8_t)FOC_ENC_CALIB_PRE_OUT;
        }
        break;

    case (uint8_t)FOC_ENC_CALIB_PRE_OUT:
        if ((calib->theta_cmd >= FOC_ENC_CALIB_OVERSHOOT_RAD) && (calib->speed_cmd == 0.0f))
        {
            calib->phase_ms = 0U;
            calib->state = (uint8_t)FOC_ENC_CALIB_PRE_BACK;
        }
        break;

    case (uint8_t)FOC_ENC_CALIB_PRE_BACK:
        if (calib->at_target == 0U)
        {
            if ((calib->theta_cmd <= 0.0f) && (calib->speed_cmd == 0.0f))
            {
                calib->at_target = 1U;
                calib->phase_ms = 0U;
            }
        }
        else if (calib->phase_ms >= FOC_ENC_CALIB_SETTLE_SHORT_MS)
        {
            calib->raw_zero_a = enc->raw; /* 从正侧逼近后的零位读数 | Raw at zero, approached from above */
            calib->pos_start_rev = enc->count_rev;
            calib->at_target = 0U;
            calib->phase_ms = 0U;
            calib->state = (uint8_t)FOC_ENC_CALIB_ROTATE_FWD;
        }
        break;

    case (uint8_t)FOC_ENC_CALIB_ROTATE_FWD:
    {
        /* 转子前进时编码器可能增计数也可能减计数: 进度按走过的距离算, 方向由拟合斜率给出
         * | Progress is the distance travelled (either count direction); the fit gives the direction */
        const float progress_rev = fabsf(enc->count_rev - calib->pos_start_rev);
        const float elec_revs = calib->theta_cmd * FOC_TWO_PI_INV;

        if ((elec_revs >= (float)ENC_CALIB_MOVE_CHECK_ELEC_REVS) && (progress_rev < ENC_CALIB_MIN_MOVE_REV))
        {
            calib->fault = FOC_ENC_CALIB_FAULT_NO_MOVE; /* 转子没跟着走 | The rotor did not follow */
            calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
        }
        else if (elec_revs > (float)ENC_CALIB_MAX_ELEC_REVS)
        {
            calib->fault = FOC_ENC_CALIB_FAULT_NO_TURN;
            calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
        }
        else if (progress_rev >= 1.0f)
        {
            /* 走满一圈: 拟合 | A full mechanical turn: fit */
            const float slope_all = foc_enc_calib_fit(calib->n_all, calib->sx_all, calib->sy_all,
                                                      calib->sxx_all, calib->sxy_all);
            const float slope_half = foc_enc_calib_fit(calib->n_half, calib->sx_half, calib->sy_half,
                                                       calib->sxx_half, calib->sxy_half);
            const float pole_real = floorf(fabsf(slope_all) + 0.5f);

            calib->slope = slope_all;
            calib->slope_half = slope_half;
            if ((pole_real < 1.0f) || (pole_real > (float)ENC_CALIB_MAX_POLE_PAIRS) ||
                (fabsf(fabsf(slope_all) - pole_real) > FOC_ENC_CALIB_SLOPE_TOL) ||
                (fabsf(fabsf(slope_half) - pole_real) > FOC_ENC_CALIB_SLOPE_TOL) ||
                ((slope_all * slope_half) <= 0.0f))
            {
                calib->fault = FOC_ENC_CALIB_FAULT_BAD_FIT; /* 失步或极对数超限 | Slipped, or out of range */
                calib->state = (uint8_t)FOC_ENC_CALIB_FAIL;
            }
            else
            {
                calib->pole_pairs = (uint8_t)pole_real;
                calib->direction = (slope_all > 0.0f) ? 1 : -1;
                calib->phase_ms = 0U;
                calib->state = (uint8_t)FOC_ENC_CALIB_ROTATE_BACK;
            }
        }
        break;
    }

    case (uint8_t)FOC_ENC_CALIB_ROTATE_BACK:
        if ((calib->theta_cmd <= -FOC_ENC_CALIB_OVERSHOOT_RAD) && (calib->speed_cmd == 0.0f))
        {
            calib->phase_ms = 0U;
            calib->state = (uint8_t)FOC_ENC_CALIB_ROTATE_RETURN;
        }
        break;

    case (uint8_t)FOC_ENC_CALIB_ROTATE_RETURN:
        if ((calib->theta_cmd >= 0.0f) && (calib->speed_cmd == 0.0f))
        {
            calib->phase_ms = 0U;
            calib->state = (uint8_t)FOC_ENC_CALIB_SETTLE;
        }
        break;

    case (uint8_t)FOC_ENC_CALIB_SETTLE:
        if (calib->phase_ms >= ENC_CALIB_ALIGN_MS)
        {
            /* 两个方向各逼近一次零位, offset 取平均 (圆周平均) | Average the two approach directions */
            const float offset_a = foc_enc_calib_offset((float)calib->pole_pairs, (float)calib->direction,
                                                        calib->raw_zero_a);
            float offset_b;

            calib->raw_zero_b = enc->raw; /* 从负侧逼近后的零位读数 | Raw at zero, approached from below */
            offset_b = foc_enc_calib_offset((float)calib->pole_pairs, (float)calib->direction, calib->raw_zero_b);

            calib->offset_rad = foc_wrap_2pi(offset_a + 0.5f * foc_wrap_plus_minus_pi(offset_b - offset_a));
            calib->valid = 1U;
            calib->state = (uint8_t)FOC_ENC_CALIB_DONE;
        }
        break;

    default:
        break;
    }
}
