/**
 * \file foc_transform.h
 * \brief 等幅值坐标变换: Clarke / Park / 反 Park / d-q 投影
 *        Amplitude-invariant coordinate transforms: Clarke / Park / Inv-Park / d-q rotation
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 */
#ifndef FOC_TRANSFORM_H
#define FOC_TRANSFORM_H

/* 两相静止坐标系 | Two-phase stationary frame (alpha-beta) */
typedef struct
{
    float alpha;
    float beta;
} foc_alpha_beta_t;

/* 两相旋转坐标系 | Two-phase rotating frame (d-q) */
typedef struct
{
    float d;
    float q;
} foc_dq_t;

/* Clarke 变换 (三相平衡 ia + ib + ic = 0) | Clarke transform:
 *   ialpha = ia,  ibeta = (ia + 2*ib) / sqrt(3) */
void foc_clarke_transform(float ia, float ib, float ic, foc_alpha_beta_t *out);

/* Park 变换 (alpha-beta -> d-q) | Park transform:
 *   id =  ialpha*cos(theta) + ibeta*sin(theta)
 *   iq = -ialpha*sin(theta) + ibeta*cos(theta) */
void foc_park_transform(const foc_alpha_beta_t *in, float sin_theta, float cos_theta, foc_dq_t *out);

/* 反 Park 变换 (d-q -> alpha-beta) | Inverse Park transform:
 *   ualpha = ud*cos(theta) - uq*sin(theta)
 *   ubeta  = ud*sin(theta) + uq*cos(theta) */
void foc_inverse_park_transform(const foc_dq_t *in, float sin_theta, float cos_theta, foc_alpha_beta_t *out);

/* d-q 矢量坐标系旋转投影 (angle = theta_old - theta_new, 支持原地输出) | d-q frame rotation (in-place safe):
 *   d' = d*cos(angle) - q*sin(angle),  q' = d*sin(angle) + q*cos(angle) */
void foc_rotate_dq(const foc_dq_t *in, float sin_angle, float cos_angle, foc_dq_t *out);

#endif /* FOC_TRANSFORM_H */
