/**
 * \file foc_transform.c
 * \brief 坐标变换实现 | Coordinate transforms implementation
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 */
#include "foc_transform.h"
#include "foc_math.h"

void foc_clarke_transform(float ia, float ib, float ic, foc_alpha_beta_t *out)
{
    (void)ic; /* 三相平衡 ia + ib + ic = 0 | Balanced 3-phase: ic is redundant */

    /* ialpha = ia,  ibeta = (ia + 2*ib) / sqrt(3) */
    out->alpha = ia;
    out->beta = (ia + 2.0f * ib) * FOC_SQRT3_INV;
}

void foc_park_transform(const foc_alpha_beta_t *in, float sin_theta, float cos_theta, foc_dq_t *out)
{
    /* id = ialpha*cos + ibeta*sin,  iq = -ialpha*sin + ibeta*cos */
    out->d = in->alpha * cos_theta + in->beta * sin_theta;
    out->q = in->beta * cos_theta - in->alpha * sin_theta;
}

void foc_inverse_park_transform(const foc_dq_t *in, float sin_theta, float cos_theta, foc_alpha_beta_t *out)
{
    /* ualpha = ud*cos - uq*sin,  ubeta = ud*sin + uq*cos */
    out->alpha = in->d * cos_theta - in->q * sin_theta;
    out->beta = in->d * sin_theta + in->q * cos_theta;
}

void foc_rotate_dq(const foc_dq_t *in, float sin_angle, float cos_angle, foc_dq_t *out)
{
    /* d' = d*cos - q*sin,  q' = d*sin + q*cos (先存临时量支持原地输出 | Temp vars for in-place safety) */
    float d = in->d * cos_angle - in->q * sin_angle;
    float q = in->d * sin_angle + in->q * cos_angle;

    out->d = d;
    out->q = q;
}
