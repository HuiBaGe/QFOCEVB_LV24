/**
 * \file foc_smo.h
 * \brief 滑模观测器 (SMO) + 锁相环 (PLL): 无感转子电角度与电角速度估计
 *        Sliding-mode observer (SMO) + PLL for sensorless rotor angle & speed estimation
 * \layer 控制算法层 (foc/), 快环每 PWM 周期执行 | Control Layer (foc/), fast loop
 *
 * 链路 | Pipeline: (u_alpha, u_beta, i_alpha, i_beta) -> Current Observer -> sat() -> LPF -> PLL -> Delay Comp -> (theta, omega_e)
 */
#ifndef FOC_SMO_H
#define FOC_SMO_H

#include <stdint.h>
#include "foc_transform.h"

typedef struct
{
    /* ---- 预计算参数 (foc_smo_init 初始化, 运行期不变) | Precomputed config ---- */
    float sample_period_s;          /* 采样周期 Ts [s] | Sample period [s] */
    float emf_coefficient;          /* 永磁磁链 psi_f [Wb] | PM flux linkage [Wb] */
    float sliding_gain;             /* 滑模增益 h [V] | Sliding gain [V] */
    float boundary_layer;           /* 饱和边界 delta [A] | Saturation boundary [A] */
    float sat_slope;                /* 线性区斜率 h / delta [V/A] | Saturation linear slope */
    float coeff_rs;                 /* (Rs / Ld) * Ts | Resistance decay coeff */
    float coeff_cross;              /* ((Ld - Lq) / Ld) * Ts | Saliency cross-coupling coeff */
    float coeff_voltage;            /* Ts / Ld [A/(V*tick)] | Voltage integration coeff */
    float emf_lpf_cutoff_rad_per_s; /* 反电动势 LPF 截止角频率 wc [rad/s] | Back-EMF LPF cutoff */
    float emf_lpf_coefficient;      /* LPF 系数 k_lpf = Ts*wc / (1 + Ts*wc) | LPF alpha */
    float compensation_delay_s;     /* 观测总延迟 td = 1/wc + Ld*delta/h + Ts [s] | Total observer delay */
    float emf_amplitude_min;        /* 反电动势归一化下限 psi_f*we_min [V] | Min EMF norm clamp */
    float pll_kp;                   /* PLL 比例增益 Kp = 2*zeta*wn | PLL proportional gain */
    float pll_ki;                   /* PLL 积分增益 Ki = wn^2 | PLL integral gain */

    /* ---- 电流观测器状态 | Current observer state ---- */
    float i_alpha_est; /* 观测电流 i_hat_alpha [A] | Estimated alpha current */
    float i_beta_est;  /* 观测电流 i_hat_beta [A] | Estimated beta current */
    float z_alpha;     /* 滑模量 z_alpha = h*sat(i_hat_a - i_a) [V] | Sliding signal alpha */
    float z_beta;      /* 滑模量 z_beta  = h*sat(i_hat_b - i_b) [V] | Sliding signal beta */

    /* ---- 滤波后反电动势 | Filtered back-EMF ---- */
    float emf_alpha; /* E_alpha [V] | Filtered alpha back-EMF */
    float emf_beta;  /* E_beta  [V] | Filtered beta back-EMF */

    /* ---- PLL 与输出 | PLL state & output ---- */
    float theta_pll; /* PLL 跟踪电角度 (未补偿延迟) [rad] | Raw PLL angle */
    float omega_e;   /* 估计电角速度 we [rad/s] | Estimated electrical speed */
    float theta;     /* 延迟补偿后输出电角度 [rad] | Delay-compensated rotor angle */
} foc_smo_t;

void foc_smo_init(foc_smo_t *smo);                          /* 按 foc_config.h 初始化系数 | Init from foc_config.h */
void foc_smo_reset(foc_smo_t *smo);                         /* 清零观测状态 (保留配置与角度) | Reset states (keep config/angle) */
float foc_smo_get_emf_amplitude(const foc_smo_t *smo);      /* 估计反电动势幅值 sqrt(Ea^2+Eb^2) [V] | Back-EMF magnitude [V] */
void foc_smo_update(foc_smo_t *smo, float u_alpha, float u_beta, float i_alpha, float i_beta); /* 单步更新 | One-step update */

#endif /* FOC_SMO_H */
