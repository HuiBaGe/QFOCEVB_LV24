/**
 * \file foc_smo.c
 * \brief 滑模观测器 (SMO) + 锁相环 (PLL) 实现 | Sliding-mode observer (SMO) + PLL implementation
 * \layer 控制算法层 (foc/), 快环每 PWM 周期调用 | Control Layer (foc/), fast loop
 */
#include "foc_smo.h"
#include "foc_math.h"
#include "foc_config.h"
#include <math.h>

void foc_smo_init(foc_smo_t *smo)
{
    const float ts = (float)CONTROL_PWM_PERIOD_S;
    const float ld = (float)MOTOR_INDUCTANCE_D_H;

    smo->sample_period_s = ts;
    smo->emf_coefficient = SMO_EMF_COEFFICIENT_V_PER_RAD_S;
    smo->sliding_gain = SMO_SLIDING_GAIN_V;
    smo->boundary_layer = SMO_BOUNDARY_LAYER_A;
    smo->sat_slope = smo->sliding_gain / smo->boundary_layer;

    /* 电流观测器预计算系数 | Precomputed current observer coefficients:
     *   coeff_rs = (Rs/Ld)*Ts,  coeff_cross = ((Ld - Lq)/Ld)*Ts,  coeff_voltage = Ts/Ld */
    smo->coeff_rs = ((float)MOTOR_RESISTANCE_OHM / ld) * ts;
    smo->coeff_cross = ((ld - (float)MOTOR_INDUCTANCE_Q_H) / ld) * ts;
    smo->coeff_voltage = ts / ld;

    /* 反电动势一阶 LPF | Back-EMF 1st-order LPF:
     *   wc = 2*pi*fc,  k_lpf = (Ts*wc) / (1 + Ts*wc) */
    smo->emf_lpf_cutoff_rad_per_s = FOC_TWO_PI * SMO_EMF_LPF_CUTOFF_HZ;
    smo->emf_lpf_coefficient = (ts * smo->emf_lpf_cutoff_rad_per_s) / (1.0f + ts * smo->emf_lpf_cutoff_rad_per_s);

    /* 二阶归一化 PLL 增益 | Normalized 2nd-order PLL gains:
     *   Kp = 2*zeta*wn,  Ki = wn^2 */
    smo->pll_kp = 2.0f * PLL_DAMPING_RATIO * PLL_NATURAL_FREQ_RAD_PER_S;
    smo->pll_ki = PLL_NATURAL_FREQ_RAD_PER_S * PLL_NATURAL_FREQ_RAD_PER_S;
    smo->emf_amplitude_min = smo->emf_coefficient * PLL_MIN_SPEED_RAD_PER_S;

    /* 观测总延迟补偿 | Total observer phase-lag delay:
     *   td = 1/wc (LPF) + Ld*delta/h (current observer) + Ts (PWM latch) */
    smo->compensation_delay_s = (1.0f / smo->emf_lpf_cutoff_rad_per_s) + (ld / smo->sat_slope) + ts;

    foc_smo_reset(smo);
}

void foc_smo_reset(foc_smo_t *smo)
{
    smo->i_alpha_est = 0.0f;
    smo->i_beta_est = 0.0f;
    smo->z_alpha = 0.0f;
    smo->z_beta = 0.0f;
    smo->emf_alpha = 0.0f;
    smo->emf_beta = 0.0f;
    smo->omega_e = 0.0f;
}

float foc_smo_get_emf_amplitude(const foc_smo_t *smo)
{
    /* |E| = sqrt(E_alpha^2 + E_beta^2) */
    return sqrtf(smo->emf_alpha * smo->emf_alpha + smo->emf_beta * smo->emf_beta);
}

/* 饱和函数 | Saturation function: v = h * clamp(x / delta, -1, 1) */
static inline float foc_smo_saturate(const foc_smo_t *smo, float error_current)
{
    if (error_current > smo->boundary_layer)
    {
        return smo->sliding_gain;
    }
    if (error_current < -smo->boundary_layer)
    {
        return -smo->sliding_gain;
    }
    return smo->sat_slope * error_current;
}

void foc_smo_update(foc_smo_t *smo, float u_alpha, float u_beta, float i_alpha, float i_beta)
{
    float cross_term;
    float di_alpha;
    float di_beta;
    float sin_theta;
    float cos_theta;
    float error_angle;
    float emf_amplitude;

    /* 1) 滑模电流观测器 (用实测电流 i 保证误差动态 Ld*dx/dt = E - z) | Sliding-mode current observer:
     *    z       = h * sat(i_hat - i)
     *    i_hat_a += -coeff_rs*i_a - we*coeff_cross*i_b + coeff_voltage*(u_a - z_a)
     *    i_hat_b +=  we*coeff_cross*i_a - coeff_rs*i_b + coeff_voltage*(u_b - z_b) */
    smo->z_alpha = foc_smo_saturate(smo, smo->i_alpha_est - i_alpha);
    smo->z_beta = foc_smo_saturate(smo, smo->i_beta_est - i_beta);

    cross_term = smo->omega_e * smo->coeff_cross;
    di_alpha = -smo->coeff_rs * i_alpha - cross_term * i_beta + smo->coeff_voltage * (u_alpha - smo->z_alpha);
    di_beta = cross_term * i_alpha - smo->coeff_rs * i_beta + smo->coeff_voltage * (u_beta - smo->z_beta);
    smo->i_alpha_est = foc_clamp(smo->i_alpha_est + di_alpha, -SMO_CURRENT_LIMIT_A, SMO_CURRENT_LIMIT_A);
    smo->i_beta_est = foc_clamp(smo->i_beta_est + di_beta, -SMO_CURRENT_LIMIT_A, SMO_CURRENT_LIMIT_A);

    /* 2) 反电动势一阶低通 | Back-EMF 1st-order LPF:
     *    E(k+1) = E(k) + k_lpf * (z(k) - E(k)) */
    smo->emf_alpha += smo->emf_lpf_coefficient * (smo->z_alpha - smo->emf_alpha);
    smo->emf_beta += smo->emf_lpf_coefficient * (smo->z_beta - smo->emf_beta);

    /* 3) 归一化 PLL 提取角速度与电角度 | Normalized PLL:
     *    delta_e = -E_alpha*cos(theta_pll) - E_beta*sin(theta_pll) = k2*sin(theta_e - theta_pll)
     *    err     = delta_e / k2   (k2 = psi_f*we, |k2| >= emf_amplitude_min)
     *    we     += Ki * Ts * err,   theta_pll = wrap_2pi(theta_pll + (we + Kp*err) * Ts) */
    foc_sincos(smo->theta_pll, &sin_theta, &cos_theta);
    error_angle = -smo->emf_alpha * cos_theta - smo->emf_beta * sin_theta;

    emf_amplitude = smo->emf_coefficient * smo->omega_e;
    if ((emf_amplitude > -smo->emf_amplitude_min) && (emf_amplitude < smo->emf_amplitude_min))
    {
        emf_amplitude = (emf_amplitude < 0.0f) ? -smo->emf_amplitude_min : smo->emf_amplitude_min;
    }
    error_angle /= emf_amplitude;

    smo->omega_e = foc_clamp(smo->omega_e + smo->pll_ki * smo->sample_period_s * error_angle,
                             -SMO_SPEED_LIMIT_RAD_PER_S, SMO_SPEED_LIMIT_RAD_PER_S);
    smo->theta_pll = foc_wrap_2pi(smo->theta_pll + (smo->omega_e + smo->pll_kp * error_angle) * smo->sample_period_s);

    /* 4) 相位延迟补偿 | Phase-lag compensation:
     *    theta = wrap_2pi(theta_pll + we * td) */
    smo->theta = foc_wrap_2pi(smo->theta_pll + smo->omega_e * smo->compensation_delay_s);
}
