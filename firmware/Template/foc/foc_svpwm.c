/**
 * \file foc_svpwm.c
 * \brief 零序注入法 SVPWM 实现 | Zero-sequence injection SVPWM implementation
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 *
 * 线性调制区 | Linear modulation limit: |u| <= vbus / sqrt(3)
 */
#include "foc_svpwm.h"
#include "foc_math.h"

#define FOC_SVPWM_SQRT3_HALF (0.86602540378f) /* sqrt(3) / 2 */
#define FOC_SVPWM_VBUS_MIN_V (1.0f)           /* 防除零母线下限 [V] | Min Vbus clamp [V] */

void foc_svpwm_calculate_duty(float ualpha, float ubeta, float vbus, foc_svpwm_t *out)
{
    float ua;
    float ub;
    float uc;
    float phase_max;
    float phase_min;
    float zero_sequence;
    float vbus_inverse;

    /* 1) 反 Clarke 变换 | Inverse Clarke transform:
     *    ua = ualpha,  ub = -0.5*ualpha + (sqrt(3)/2)*ubeta,  uc = -0.5*ualpha - (sqrt(3)/2)*ubeta */
    ua = ualpha;
    ub = -0.5f * ualpha + FOC_SVPWM_SQRT3_HALF * ubeta;
    uc = -0.5f * ualpha - FOC_SVPWM_SQRT3_HALF * ubeta;

    /* 2) 零序分量注入 | Zero-sequence injection: u_z = -0.5 * (u_max + u_min) */
    phase_max = (ua > ub) ? ((ua > uc) ? ua : uc) : ((ub > uc) ? ub : uc);
    phase_min = (ua < ub) ? ((ua < uc) ? ua : uc) : ((ub < uc) ? ub : uc);
    zero_sequence = -0.5f * (phase_max + phase_min);

    /* 3) 占空比换算 | Duty calculation: d_i = 0.5 + (u_i + u_z) / vbus */
    if (vbus < FOC_SVPWM_VBUS_MIN_V)
    {
        vbus = FOC_SVPWM_VBUS_MIN_V;
    }
    vbus_inverse = 1.0f / vbus;
    out->duty[0] = foc_clamp(0.5f + (ua + zero_sequence) * vbus_inverse, 0.0f, 1.0f);
    out->duty[1] = foc_clamp(0.5f + (ub + zero_sequence) * vbus_inverse, 0.0f, 1.0f);
    out->duty[2] = foc_clamp(0.5f + (uc + zero_sequence) * vbus_inverse, 0.0f, 1.0f);

    /* 4) 扇区判定 1~6 (调试观测用) | Sector 1..6 (debug only) */
    if (ua >= ub)
    {
        out->sector = (ub >= uc) ? 1u : ((ua >= uc) ? 6u : 5u);
    }
    else
    {
        out->sector = (ub >= uc) ? ((ua >= uc) ? 2u : 3u) : 4u;
    }
}
