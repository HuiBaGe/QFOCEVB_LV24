/**
 * \file foc_math.h
 * \brief 控制层浮点数学工具: 常量 / 限幅 / 角度归一化 / 查表 sin-cos
 *        Control-layer float math utilities: constants, clamp, angle wrap, LUT sin/cos
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 */
#ifndef FOC_MATH_H
#define FOC_MATH_H

#include <stdint.h>

/* ---- 数学常量 | Mathematical constants ---- */
#define FOC_PI (3.14159265358979f)
#define FOC_TWO_PI (6.28318530717959f)
#define FOC_HALF_PI (1.57079632679490f)
#define FOC_TWO_PI_INV (0.15915494309190f) /* 1 / (2*pi) */
#define FOC_SQRT3_INV (0.57735027f)        /* 1 / sqrt(3) */
#define FOC_ONE_THIRD (0.33333334f)        /* 1 / 3 */

/* ---- 第一象限正弦表 | First-quadrant sine LUT ---- */
#define FOC_SIN_TABLE_SIZE (256u)      /* 象限分段数 (须为 2 的幂) | Segments per quadrant (power of 2) */
#define FOC_SIN_TABLE_INDEX_BITS (8u)  /* log2(FOC_SIN_TABLE_SIZE) */

/* g_foc_sin_table[i] = sin(i * (pi/2) / N), i = 0..N */
extern const float g_foc_sin_table[FOC_SIN_TABLE_SIZE + 1u];

/* 限幅 | Clamp: clamp(x, low, high) */
static inline float foc_clamp(float x, float low, float high)
{
    if (x > high)
    {
        return high;
    }
    if (x < low)
    {
        return low;
    }
    return x;
}

/* 绝对值 | Absolute value: |x| */
static inline float foc_abs(float x)
{
    return (x < 0.0f) ? -x : x;
}

/* 角度归一化到 [0, 2*pi) | Wrap angle to [0, 2*pi):
 *   wrap_2pi(a) = a - floor(a / (2*pi)) * 2*pi */
static inline float foc_wrap_2pi(float angle)
{
    int turns = (int)(angle * FOC_TWO_PI_INV);

    angle -= (float)turns * FOC_TWO_PI;
    if (angle < 0.0f)
    {
        angle += FOC_TWO_PI;
    }
    else if (angle >= FOC_TWO_PI)
    {
        angle -= FOC_TWO_PI;
    }
    return angle;
}

/* 角度归一化到 [-pi, pi) | Wrap angle to [-pi, pi) */
static inline float foc_wrap_plus_minus_pi(float angle)
{
    angle = foc_wrap_2pi(angle);
    if (angle >= FOC_PI)
    {
        angle -= FOC_TWO_PI;
    }
    return angle;
}

/* 查表法线性插值求 sin/cos (入参应在 [0, 2*pi) 附近) | LUT linear-interpolated sin/cos */
void foc_sincos(float theta, float *sin_out, float *cos_out);

#endif /* FOC_MATH_H */
