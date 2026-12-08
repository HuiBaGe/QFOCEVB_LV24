/**
 * \file foc_pi.h
 * \brief 带条件积分抗饱和的浮点 PI 控制器 | Float PI controller with conditional-integration anti-windup
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 *
 * 离散公式 | Discrete form (Forward Euler, sample period Ts):
 *   u(k)   = clamp(Kp * e(k) + I(k), limit_min, limit_max)
 *   I(k+1) = I(k) + Ki * Ts * e(k)   (未饱和或误差朝退饱和方向时积分 | integrate if unsaturated or unwinding)
 */
#ifndef FOC_PI_H
#define FOC_PI_H

typedef struct
{
    float kp;              /* 比例增益 Kp | Proportional gain */
    float ki;              /* 积分增益 Ki | Integral gain */
    float sample_period_s; /* 采样周期 Ts [s] | Sample period [s] */
    float integral;        /* 积分累加项 I | Integrator state */
} foc_pi_t;

/* 配置增益与周期 | Set PI gains and sample period */
static inline void foc_pi_set_gains(foc_pi_t *pi, float kp, float ki, float sample_period_s)
{
    pi->kp = kp;
    pi->ki = ki;
    pi->sample_period_s = sample_period_s;
}

/* 清零积分器 | Reset integrator: I = 0 */
static inline void foc_pi_reset(foc_pi_t *pi)
{
    pi->integral = 0.0f;
}

/* 预置积分器 (无扰切换用) | Preload integrator for bumpless transfer */
static inline void foc_pi_set_integral(foc_pi_t *pi, float integral)
{
    pi->integral = integral;
}

/* 未限幅输出 | Unclamped output: u = Kp * error + I */
static inline float foc_pi_calculate_output(const foc_pi_t *pi, float error)
{
    return pi->kp * error + pi->integral;
}

/* 积分一步 | Integrate one step: I += Ki * Ts * error */
static inline void foc_pi_integrate(foc_pi_t *pi, float error)
{
    pi->integral += pi->ki * pi->sample_period_s * error;
}

/* 限幅 PI 执行一步 (含条件积分抗饱和) | Run clamped PI with anti-windup */
static inline float foc_pi_run(foc_pi_t *pi, float error, float limit_max, float limit_min)
{
    float output = foc_pi_calculate_output(pi, error);
    float saturated;

    if (output > limit_max)
    {
        saturated = limit_max;
        if (error < 0.0f)
        {
            foc_pi_integrate(pi, error);
        }
    }
    else if (output < limit_min)
    {
        saturated = limit_min;
        if (error > 0.0f)
        {
            foc_pi_integrate(pi, error);
        }
    }
    else
    {
        saturated = output;
        foc_pi_integrate(pi, error);
    }
    return saturated;
}

#endif /* FOC_PI_H */
