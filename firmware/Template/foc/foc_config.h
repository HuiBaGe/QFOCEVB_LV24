/**
 * \file foc_config.h
 * \brief 无感 FOC 参数配置 (电机 / IF 起动 / 闭环 / 观测器 / 保护 / 电位计)
 *        Sensorless FOC configuration (Motor / IF startup / Loops / SMO-PLL / Protections / Pot)
 * \layer 控制算法层 (foc/) 配置头文件 | Control Layer (foc/) config header
 *
 * 换算约定 | Unit conversions: f_e [Hz] = n [rpm] * P / 60,  we [rad/s] = 2*pi * f_e,  E [V] = psi_f * we
 */
#ifndef FOC_CONFIG_H
#define FOC_CONFIG_H

#include "defines.h"

/* ---- 控制周期 | Control periods ---- */
#define CONTROL_PWM_PERIOD_S (1.0f / (float)PWM_FREQUENCY_HZ) /* 电流环/SMO 周期 Ts [s] | Fast loop period [s] */
#define CONTROL_TASK_PERIOD_S (0.001f)                        /* 速度环/状态机周期 [s] | Slow task period [s] */

/* ============================================================================
 *  1. 电机参数 | Motor Parameters (PMSM d-q model)
 *     ud = Rs*id + Ld*did/dt - we*Lq*iq
 *     uq = Rs*iq + Lq*diq/dt + we*(Ld*id + psi_f)
 *     Kt = 1.5 * P * psi_f [N*m/A],  psi_f = E_ll_peak / (sqrt(3)*we) ~= 5.513 / (P * Kv)
 * ============================================================================ */
#define MOTOR_POLE_PAIRS (9u)            /* 极对数 P | Pole pairs */
#define SPEED_MAX_RPM (10000u)           /* 最高机械转速 [rpm] | Max mechanical speed [rpm] */
#define MOTOR_RESISTANCE_OHM (0.083f)    /* 定子相电阻 Rs [Ohm] | Phase resistance [Ohm] */
#define MOTOR_INDUCTANCE_D_H (30e-6f)    /* d 轴电感 Ld [H] | d-axis inductance [H] */
#define MOTOR_INDUCTANCE_Q_H (33e-6f)    /* q 轴电感 Lq [H] | q-axis inductance [H] */
#define MOTOR_FLUX_LINKAGE_WB (9.14e-4f) /* 永磁体磁链 psi_f [Wb] | PM flux linkage [Wb] */

/* ============================================================================
 *  2. IF 强拖起动与投影切换 | IF Startup & Dual-DQ Projection Switch
 *     ALIGN -> RAMP -> SWITCH (projection) -> RUN -> DECELERATION -> IDLE
 * ============================================================================ */
#define IF_ALIGN_CURRENT_A (1.0f) /* 定位电流 Id [A] | Alignment current [A] */
#define IF_ALIGN_HOLD_MS (1000u)  /* 定位保持时间 [ms] | Alignment hold time [ms] */

#define IF_START_CURRENT_A (1.0f)                    /* 开环启动电流幅值 [A] | Open-loop current [A] */
#define IF_OPENLOOP_ACCELERATION_RPM_PER_S (1000.0f) /* 开环机械加速度 [rpm/s] | Open-loop accel [rpm/s] */
#define IF_OPENLOOP_ACCELERATION_HZ_PER_S ((float)IF_OPENLOOP_ACCELERATION_RPM_PER_S * (float)MOTOR_POLE_PAIRS / 60.0f) /* 换算电角加速度 [Hz/s] */
#define IF_OPENLOOP_START_SPEED_RPM (15u)            /* 开环起始转速 [rpm] | Open-loop start speed [rpm] */
#define IF_OPENLOOP_MAX_SPEED_RPM (2000u)            /* 开环最高转速 [rpm] | Open-loop max speed [rpm] */

/* 投影切换与 d 轴电流递减 | Projection switch & d-axis current ramp:
 *   a_id = |switch_id_a - CURRENT_LOOP_D_REF_A| / (IF_SWITCH_ID_RAMP_MS * 1ms) [A/s] */
#define IF_SWITCH_SPEED_RPM IF_OPENLOOP_MAX_SPEED_RPM /* 切闭环及闭环最低转速 [rpm] | Switch & min closed-loop speed [rpm] */
#define IF_SWITCH_ID_RAMP_MS (200u)                   /* 投影后 Id 递减到目标值时间 [ms] | Projected Id ramp time [ms] */

/* 观测器收敛判据 | Observer convergence criteria:
 *   |n_smo - n_ol| < IF_CONVERGE_SPEED_ERROR_RPM  &&  E_smo >= IF_CONVERGE_EMF_RATIO * (psi_f*2*pi*f_ol) */
#define IF_CONVERGE_SPEED_ERROR_RPM (50.0f) /* 转速偏差上限 [rpm] | Max speed error [rpm] */
#define IF_CONVERGE_EMF_RATIO (0.5f)        /* 反电动势幅值最低比例 | Min back-EMF ratio */
#define IF_CONVERGE_HOLD_MS (100u)          /* 连续收敛保持时间 [ms] | Convergence hold time [ms] */
#define IF_SWITCH_TIMEOUT_MS (300u)         /* 达切换转速后收敛超时 [ms] | Switch wait timeout [ms] */

/* 开环失步检测与停机保持 | Open-loop lost-sync & decel hold:
 *   |n_ol| > IF_LOST_SYNC_BLANK_RPM  &&  dir*n_smo < (1 - IF_LOST_SYNC_SPEED_RATIO) * |n_ol| */
#define IF_LOST_SYNC_BLANK_RPM ((float)IF_SWITCH_SPEED_RPM - 100.0f) /* 失步检测起始转速 [rpm] | Blank speed [rpm] */
#define IF_LOST_SYNC_SPEED_RATIO (0.4f)                              /* 失步转速跌落比例 | Lost-sync drop ratio */
#define IF_LOST_SYNC_CONFIRM_MS (300u)                               /* 失步确认时间 [ms] | Lost-sync confirm [ms] */
#define IF_DECELERATION_HOLD_MS (100u)                               /* 减速到 0 后保持时间 [ms] | Zero-speed hold [ms] */

/* ============================================================================
 *  3. 闭环控制参数 | Closed-Loop Control Parameters
 *     电流环 | Current PI: Kp = L*wc, Ki = R*wc (wc = 2*pi*CURRENT_LOOP_BANDWIDTH_HZ)
 *     速度环 | Speed PI  : iq_ref = Kp*e + Ki*integral(e)dt,  Ti = Kp/Ki (建议 0.1~0.5 s)
 * ============================================================================ */
#define CURRENT_LOOP_BANDWIDTH_HZ (1000.0f) /* 电流环带宽 [Hz] (<= f_pwm/20) | Current-loop bandwidth [Hz] */
#define CURRENT_LOOP_D_REF_A (0.0f)         /* 闭环 d 轴电流目标 [A] (id=0) | Closed-loop d-axis ref [A] */

#define SPEED_LOOP_KP_A_PER_RPM (0.005f)      /* 速度环 Kp [A/rpm] | Speed PI Kp [A/rpm] */
#define SPEED_LOOP_KI_A_PER_RPM_S (0.025f)    /* 速度环 Ki [A/(rpm*s)] | Speed PI Ki [A/(rpm*s)] */
#define SPEED_LOOP_OUTPUT_LIMIT_A (30.0f)     /* 速度环输出限幅 (iq 上限) [A] | Max iq torque current [A] */
#define SPEED_ACCELERATION_RPM_PER_S (500.0f) /* 闭环加速度 [rpm/s] | Closed-loop acceleration [rpm/s] */
#define SPEED_DECELERATION_RPM_PER_S (500.0f) /* 闭环减速度 [rpm/s] | Closed-loop deceleration [rpm/s] */

/* ============================================================================
 *  4. 观测器参数 | SMO + PLL Observer Parameters
 *     h     = SMO_SLIDING_GAIN_RATIO   * E_max       (> 1)
 *     delta = SMO_BOUNDARY_LAYER_RATIO * h * Ts / Ld (>= 1)
 *     f_c   = SMO_EMF_LPF_CUTOFF_RATIO * f_max       (<= f_pwm / 4)
 *     w_lim = SMO_SPEED_LIMIT_RATIO    * we_max      (> 1)
 * ============================================================================ */
#define SMO_EMF_COEFFICIENT_V_PER_RAD_S (MOTOR_FLUX_LINKAGE_WB) /* 反电动势系数 psi_f [V/(rad/s)] */
#define SMO_SLIDING_GAIN_RATIO (2.0f)                           /* 滑模增益倍数 (> 1) | Sliding gain ratio */
#define SMO_BOUNDARY_LAYER_RATIO (2.4f)                         /* 饱和边界倍数 (>= 1) | Boundary layer ratio */
#define SMO_EMF_LPF_CUTOFF_RATIO (5.0f)                         /* 反电动势 LPF 截止倍数 | EMF LPF cutoff ratio */
#define SMO_SPEED_LIMIT_RATIO (2.0f)                            /* 观测角速度限幅倍数 (> 1) | Speed clamp ratio */
#define SMO_CURRENT_LIMIT_A (60.0f)                             /* 观测电流限幅 [A] | Observer current clamp [A] */

/* 派生绝对值 (由电机参数与倍数自动计算, 勿手改) | Derived values (auto-computed) */
#define SMO_MAX_ELEC_SPEED_RAD_PER_S (6.2832f * (float)SPEED_MAX_RPM * (float)MOTOR_POLE_PAIRS / 60.0f)
#define SMO_EMF_AMPLITUDE_MAX_V (MOTOR_FLUX_LINKAGE_WB * SMO_MAX_ELEC_SPEED_RAD_PER_S)
#define SMO_SLIDING_GAIN_V (SMO_SLIDING_GAIN_RATIO * SMO_EMF_AMPLITUDE_MAX_V)
#define SMO_BOUNDARY_LAYER_A (SMO_BOUNDARY_LAYER_RATIO * SMO_SLIDING_GAIN_V * CONTROL_PWM_PERIOD_S / (float)MOTOR_INDUCTANCE_D_H)
#define SMO_EMF_LPF_CUTOFF_HZ (SMO_EMF_LPF_CUTOFF_RATIO * (float)SPEED_MAX_RPM * (float)MOTOR_POLE_PAIRS / 60.0f)
#define SMO_SPEED_LIMIT_RAD_PER_S (SMO_SPEED_LIMIT_RATIO * SMO_MAX_ELEC_SPEED_RAD_PER_S)

/* 逆变器误差补偿 (仅作用于观测器电压) | Inverter voltage error compensation for SMO:
 *   dV = Vbus * (SMO_DEADTIME_COMP_S * f_pwm) + SMO_VOLT_DROP_COMP_V */
#define SMO_DEADTIME_COMP_S (300e-9f) /* 死区补偿时间 [s] | Dead-time compensation [s] */
#define SMO_VOLT_DROP_COMP_V (0.05f)  /* 管压降补偿 [V] | Switch voltage-drop comp [V] */

/* 二阶归一化 PLL | 2nd-order normalized PLL: Kp = 2*zeta*wn, Ki = wn^2 */
#define PLL_DAMPING_RATIO (1.0f)            /* 阻尼比 zeta | Damping ratio */
#define PLL_NATURAL_FREQ_RAD_PER_S (300.0f) /* 自然频率 wn [rad/s] | Natural frequency [rad/s] */
#define PLL_MIN_SPEED_RAD_PER_S (6.2832f * ((float)IF_OPENLOOP_START_SPEED_RPM * (float)MOTOR_POLE_PAIRS / 60.0f))

/* ============================================================================
 *  5. 保护参数 | Protection Parameters (桥臂使能期生效 | Active when PWM enabled)
 * ============================================================================ */
#define PROTECT_OVERCURRENT_TRIP_A (20.0f)     /* 软件过流阈值 [A] | Software OC threshold [A] */
#define PROTECT_OVERCURRENT_CONFIRM_COUNT (3u) /* 过流连续确认拍数 | OC confirm PWM ticks */
#define PROTECT_OVERVOLTAGE_V (26.0f)          /* 母线过压阈值 [V] | Bus OV threshold [V] */
#define PROTECT_UNDERVOLTAGE_V (10.0f)         /* 母线欠压阈值 [V] | Bus UV threshold [V] */

/* ============================================================================
 *  6. 调速电位计 | Speed Potentiometer (V_min..V_max -> IF_SWITCH_SPEED_RPM..SPEED_MAX_RPM)
 *     n = n_min + (V - V_min) * (n_max - n_min) / (V_max - V_min)
 * ============================================================================ */
#define SPEED_POT_OFF_VOLTAGE_V (0.4f) /* 停机与清故障阈值 V_off [V] | Stop & clear-fault threshold [V] */
#define SPEED_POT_HYSTERESIS_V (0.1f)  /* 开关迟滞 V_hyst [V] (开启 = V_off + V_hyst) | Hysteresis [V] */
#define SPEED_POT_MIN_VOLTAGE_V (0.5f) /* 线性起点 V_min [V] | Linear min voltage [V] */
#define SPEED_POT_MAX_VOLTAGE_V (2.5f) /* 线性终点 V_max [V] | Linear max voltage [V] */

#endif /* FOC_CONFIG_H */
