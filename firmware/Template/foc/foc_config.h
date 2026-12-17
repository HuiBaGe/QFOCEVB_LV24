/**
 * \file foc_config.h
 * \brief 有感 FOC 参数配置 (电机 / 三环 / 编码器 / 编码器校准 / 保护 / 电位计)
 *        Sensored FOC configuration (Motor / Loops / Encoder / Encoder calibration / Protections / Pot)
 * \layer 控制算法层 (foc/) 配置头文件 | Control Layer (foc/) config header
 *
 * 换算约定 | Unit conversions: f_e [Hz] = n [rpm] * P / 60,  we [rad/s] = 2*pi * f_e,  E [V] = psi_f * we
 * 位置单位是机械圈 [rev] (多圈, 上电或清零处为 0) | Position is in mechanical revolutions (multi-turn)
 */
#ifndef FOC_CONFIG_H
#define FOC_CONFIG_H

#include "defines.h"

/* ---- 控制周期 | Control periods ---- */
#define CONTROL_PWM_PERIOD_S (1.0f / (float)PWM_FREQUENCY_HZ) /* 电流环/编码器周期 Ts [s] | Fast loop period [s] */
#define CONTROL_TASK_PERIOD_S (0.001f)                        /* 速度环/位置环/状态机周期 [s] | Slow task period [s] */

/* ============================================================================
 *  1. 电机参数 | Motor Parameters (PMSM d-q model)
 *     ud = Rs*id + Ld*did/dt - we*Lq*iq
 *     uq = Rs*iq + Lq*diq/dt + we*(Ld*id + psi_f)
 *     Kt = 1.5 * P * psi_f [N*m/A],  psi_f = E_ll_peak / (sqrt(3)*we) ~= 5.513 / (P * Kv)
 *     极对数 / 电角度零位由编码器校准得到 (第 4 节)
 * ============================================================================ */
#define MOTOR_POLE_PAIRS (4u)              /* 极对数 P (默认值 = 编码器校准实测结果) | Pole pairs (from the encoder calibration) */
#define SPEED_MAX_RPM (3000u)              /* 最高机械转速 [rpm] | Max mechanical speed [rpm] */
#define MOTOR_RESISTANCE_OHM (1.0f)        /* 定子相电阻 Rs [Ohm] (默认值 = 实测值, 冷态 1.00 ~ 1.05 Ohm) | Phase resistance [Ohm] */
#define MOTOR_INDUCTANCE_D_H (1.46e-3f)    /* d 轴电感 Ld [H] (默认值 = 实测 1.44 ~ 1.48 mH) | d-axis inductance [H] */
#define MOTOR_INDUCTANCE_Q_H (1.44e-3f)    /* q 轴电感 Lq [H] (默认值 = 实测 1.42 ~ 1.48 mH) | q-axis inductance [H] */
#define MOTOR_FLUX_LINKAGE_WB (0.0065f)    /* 永磁体磁链 psi_f [Wb]: psi_f = E_phase_peak / we, 实测 1000 rpm 时 uq 约 2.84 V
                                           * (速度环 / 位置环不用它, 只有加速度前馈和惯量换算用) | PM flux linkage */

/* ---- 转动惯量 | Rotor inertia: 由用户填写 | filled in by the user ----
 * 转子 (含负载) 的转动惯量 J [kg*m^2]。本固件只在位置环的加速度前馈里用到它 (第 2 节
 * POSITION_LOOP_ACCEL_FF_ENABLE), 其余控制不依赖惯量。
 * 测法: 电机空载闭环加速, 记下 q 轴电流 iq [A] 和机械角加速度 alpha [rad/s^2]:
 *   J = Kt * iq / alpha,  Kt = 1.5 * P * psi_f [N*m/A]
 * 常见量级: 3505 这类云台电机约 1e-6 ~ 1e-5, 57 机座伺服约 1e-4 ~ 1e-3。 */
#define MOTOR_ROTOR_INERTIA_KG_M2 (0.0f) /* 转动惯量 J [kg*m^2] (0 = 没有加速度前馈) | Rotor inertia */

/* ============================================================================
 *  2. 三环控制参数 | Current / Speed / Position Loops
 *     电流环 | Current PI: Kp = L*wc, Ki = R*wc (wc = 2*pi*CURRENT_LOOP_BANDWIDTH_HZ)
 *     速度环 | Speed PI  : iq_ref = Kp*e + Ki*integral(e)dt,  Ti = Kp/Ki (建议 0.05~0.2 s)
 *     位置环 | Position P: n_ref = 轨迹速度 * VEL_FF + Kp*(pos_ref - pos) [rpm], 位置模式不再做转速斜坡
 * ============================================================================ */
#define CURRENT_LOOP_BANDWIDTH_HZ (1000.0f) /* 电流环带宽 [Hz] (<= f_pwm/20) | Current-loop bandwidth [Hz] */
#define CURRENT_LOOP_D_REF_A (0.0f)         /* 闭环 d 轴电流目标 [A] (id=0) | Closed-loop d-axis ref [A] */

/*   速度环 Kp 的大小取决于电机: 环路增益约 Kp*Kt/J (Kt = 1.5*P*psi_f 转矩常数, J 转动惯量)。
 *   Kp = 25*J/Kt 时响应最快 (带宽约 40 Hz, 再大就受编码器延迟限制而振荡); 不知道 J 时从小往大试:
 *   给 300 rpm 阶跃, 出现明显超调 / 振荡就退回一半。Ki = Kp / Ti, Ti 取 0.05 ~ 0.2 s (Ki 越大定位收尾越快)
 *   | Kp = 25*J/Kt is the practical maximum (bandwidth ~40 Hz); start low, double until the step
 *   | response overshoots, then halve. Ki = Kp / Ti with Ti = 0.05 ... 0.2 s
 *   默认值是本板配套电机 (Rs 1 Ohm, L 1.5 mH, 4 对极, Kt 约 0.04 N*m/A, 小惯量) 的实测结果:
 *   Kp 0.0012 临界, 0.0024 以上振荡 | the defaults were measured on the reference motor:
 *   Kp 0.0012 is marginal, 0.0024 and above oscillate */
#define SPEED_LOOP_KP_A_PER_RPM (0.0006f)       /* 速度环 Kp [A/rpm] | Speed PI Kp [A/rpm] */
#define SPEED_LOOP_KI_A_PER_RPM_S (0.012f)      /* 速度环 Ki [A/(rpm*s)] | Speed PI Ki [A/(rpm*s)] */
#define SPEED_LOOP_OUTPUT_LIMIT_A (2.0f)        /* 速度环输出限幅 (iq 上限) [A], 按电机额定电流取 | Max iq */
#define SPEED_ACCELERATION_RPM_PER_S (2000.0f)  /* 闭环加速度 [rpm/s] | Closed-loop acceleration [rpm/s] */
#define SPEED_DECELERATION_RPM_PER_S (2000.0f)  /* 闭环减速度 [rpm/s] | Closed-loop deceleration [rpm/s] */
#define SPEED_STOP_RPM (5.0f)                   /* 停机: 转速给定归零后实测转速低于此值关 PWM | Stop threshold [rpm] */
#define SPEED_MIN_RPM (1)                       /* 最小非零转速指令 [rpm], 再小按停机处理 | Min non-zero target */

/* 位置环 (外环) | Outer position loop
 *   位置给定先经过梯形轨迹 (速度上限 POSITION_LOOP_SPEED_LIMIT, 加速度 POSITION_LOOP_ACCEL, 按减速度恰好停在目标点),
 *   转速指令 n_ref = VEL_FF * 轨迹速度 + Kp * (pos_ref - pos), 限幅到 +-POSITION_LOOP_SPEED_LIMIT, 直接给速度环
 *   | Trapezoidal position profile (velocity / acceleration limits, stops exactly on the target),
 *   | n_ref = VEL_FF * profile velocity + Kp * position error, passed to the speed loop without a ramp
 *   位置环增益 Kp 越大到位越快, 太大会超调 / 振荡 (与速度环带宽和惯量有关)
 *   参考值 (配套电机): Kp 20 时 5 圈行程约 0.7 s 进入 +-0.01 圈, 静差约 0.3 度机械角
 *   | measured on the reference motor with Kp = 20: 5 rev in ~0.7 s, residual ~0.3 deg */
#define POSITION_LOOP_KP_PER_S (20.0f)                 /* 位置环 Kp [1/s] | Position loop gain [1/s] */
#define POSITION_LOOP_SPEED_LIMIT_RPM (1000.0f)        /* 位置轨迹的最高转速 = 转速指令限幅 [rpm] | Profile speed limit */
#define POSITION_LOOP_VEL_FF (1.0f)                    /* 速度前馈系数 (0~1): 位置轨迹的速度直接前馈到转速指令, 跟踪大行程时不用靠位置误差产生速度 | Velocity feed-forward */
#define POSITION_LOOP_ACCEL_FF_ENABLE (0u)             /* 1 = 加速度前馈 (需要 MOTOR_ROTOR_INERTIA_KG_M2 与磁链) | Accel FF */
#define POSITION_LOOP_ACCEL_RPM_PER_S (2000.0f)        /* 位置轨迹的加速度 = 减速度 [rpm/s] | Profile acceleration */
#define POSITION_LOOP_FOLLOWING_ERROR_REV (1.0f)       /* 位置跟随误差上限 [rev], 超过并持续报故障 | Following-error limit */
#define POSITION_LOOP_FOLLOWING_ERROR_MS (200u)        /* 跟随误差确认时间 [ms] | Following-error confirm time */
#define POSITION_TARGET_LIMIT_REV (1000.0f)            /* 位置给定限幅 [rev]。位置是 float [圈], ±1000 圈内分辨率约 0.02 度机械角 | Position target clamp */

/* ============================================================================
 *  3. 编码器 | Encoder (KTH5502, 16 位绝对机械角, 驱动见 src/encoder/kth5502.c)
 *     电角度 theta_e = wrap(dir * P * theta_enc + offset),  theta_enc = raw / 65536 * 2*pi (编码器计数角)
 *     转速 n = we * 60 / (2*pi*P), 多圈位置 = dir * (计数位置 - 零点): 转矩为正的方向为正
 *     转速由跟踪电角度的二阶 PLL 得到; 用于 Park 变换的角度用 PLL 转速补偿角度的"年龄"
 * ============================================================================ */
#define ENCODER_RAW_MAX (65536.0f) /* 角度原始值满量程 | Raw counts per turn */
/* 芯片的角度刷新周期 [s]: 实测 Status.Roll_cnt 每秒变 1430 次 (DIG_FLT 出厂值为 0, 已是最快) */
#define ENCODER_UPDATE_PERIOD_S (0.7e-3f)
/* 1 = 用 Roll_cnt 判断角度刚刷新, 按实际年龄补偿; 0 = 一律按半个刷新周期补偿 | Track the age of the sample */
#define ENCODER_UPDATE_AGE_TRACK_ENABLE (1u)
/* 刷新周期之外的附加延迟 [s] (芯片内部转换 / 滤波): 实测配套电机 +-300 / 600 / 1000 rpm 下 id 平均值 < 0.004 A
 * (电角度误差 < 1.5 度), 取 0 即可 | measured: id_avg < 0.004 A up to 1000 rpm, so 0 */
#define ENCODER_EXTRA_LATENCY_S (0.0f)
/* 二阶 PLL | Speed PLL: Kp = 2*zeta*wn, Ki = wn^2 (跟踪电角度, 输出电角速度) */
#define ENCODER_PLL_DAMPING_RATIO (1.0f)                 /* 阻尼比 zeta | Damping ratio */
#define ENCODER_PLL_NATURAL_FREQ_RAD_PER_S (300.0f)      /* 自然频率 wn [rad/s] | Natural frequency */
#define ENCODER_FAULT_TICKS (100u)                       /* 连续无效帧达到此数判编码器故障 (100 = 5ms) | Fault threshold */
/* 上电时的校准值 | Calibration at power-up:
 *   1 = 直接用下面三个值 (上一次校准的结果写在这里), 不必每次上电校准; 0 = 必须先调用编码器校准
 *   ENCODER_OFFSET_RAD: 电角度 0 (转子 d 轴在 A 相轴上) 时的 theta_e 表达式里的 offset [rad] */
#define ENCODER_USE_COMPILE_TIME_CALIB (1u) /* 1 = 用编译期校准值 (下面三个是实测结果, 换电机 / 挪编码器后改回 0 重新校准) | Use the compile-time calibration */
#define ENCODER_DIRECTION (+1)              /* 电角度增大时编码器计数的方向 (+1 / -1) | Encoder count direction */
#define ENCODER_OFFSET_RAD (3.71f)          /* 电角度零位对应的 offset [rad] (实测 3.689 / 3.725 两次平均) | Electrical zero offset [rad] */

/* ============================================================================
 *  4. 编码器校准 | Encoder calibration (foc_enc_calib.c, 由应用调用 motor_ctrl_encoder_calibrate_start())
 *     转子须能自由转动, 全程约 6 s (4 对极):
 *       1) 电角度 0 处通 Id 把转子拉到零位附近
 *       2) 电流矢量慢速离开再回到零位 (从一侧逼近), 记编码器读数 raw_a
 *       3) 电流矢量加速到拖动速度正转一整圈 (机械), 最小二乘拟合 命令电角度 ~ 编码器计数角:
 *          斜率 = dir * P -> 极对数与方向 (整圈、后半圈各拟合一次, 须一致)
 *       4) 按减速曲线拖回, 越过零位一点, 再慢速回到零位 (从另一侧逼近), 记 raw_b
 *       5) offset 由两次读数平均得到 (两次逼近方向相反, 摩擦 / 齿槽造成的停点偏差抵消)
 *     结果留在 RAM (g_motor_ctrl.enc_calib), 并立即用于编码器跟踪; 要保留到下次上电, 把结果填到第 3 节
 * ============================================================================ */
#define ENC_CALIB_CURRENT_A (1.0f)                 /* 拖动电流 Id [A] (小电流, 须能带动转子) | Drag current */
#define ENC_CALIB_ALIGN_MS (300u)                  /* 零位定位保持时间 [ms] | Alignment hold time */
#define ENC_CALIB_ELEC_SPEED_RAD_PER_S (6.2832f * 2.0f) /* 拖动电角速度 [rad/s] (2 电角转/s) | Drag electrical speed */
#define ENC_CALIB_ELEC_ACCEL_RAD_PER_S2 (6.2832f * 10.0f) /* 拖动电角加速度 [rad/s^2] | Drag electrical acceleration */
#define ENC_CALIB_MAX_POLE_PAIRS (60u)             /* 极对数上限, 拟合结果超过它判失败 | Upper limit of pole pairs */
#define ENC_CALIB_MAX_ELEC_REVS (240u)             /* 命令电角度转了这么多圈还没转满一圈机械 -> 失败 | No rotation limit */
#define ENC_CALIB_MOVE_CHECK_ELEC_REVS (4u)        /* 命令转过这么多电角度时转子至少要走 ENC_CALIB_MIN_MOVE_REV | */
#define ENC_CALIB_MIN_MOVE_REV (1.0f / 128.0f)     /* 判定 "转子动了" 的最小机械位移 [rev] | Min movement to accept */
#define ENC_CALIB_MAX_RESIDUAL_RAD (0.5236f)       /* 拟合残差上限 [rad] (30 度电角度), 超过说明失步 | Max fit residual */
#define ENC_CALIB_TIMEOUT_MS (60000u)              /* 校准总超时 [ms] | Overall timeout */

/* ============================================================================
 *  5. 保护参数 | Protection Parameters (桥臂使能期生效 | Active when PWM enabled)
 * ============================================================================ */
#define PROTECT_OVERCURRENT_TRIP_A (20.0f)     /* 软件过流阈值 [A] | Software OC threshold [A] */
#define PROTECT_OVERCURRENT_CONFIRM_COUNT (3u) /* 过流连续确认拍数 | OC confirm PWM ticks */
#define PROTECT_OVERVOLTAGE_V (26.0f)          /* 母线过压阈值 [V] | Bus OV threshold [V] */
#define PROTECT_UNDERVOLTAGE_V (10.0f)         /* 母线欠压阈值 [V] | Bus UV threshold [V] */

/* ============================================================================
 *  6. 调速电位计 | Speed Potentiometer (V_min..V_max -> SPEED_POT_MIN_RPM..SPEED_MAX_RPM)
 *     n = n_min + (V - V_min) * (n_max - n_min) / (V_max - V_min)
 * ============================================================================ */
#define SPEED_POT_OFF_VOLTAGE_V (0.4f) /* 停机与清故障阈值 V_off [V] | Stop & clear-fault threshold [V] */
#define SPEED_POT_HYSTERESIS_V (0.1f)  /* 开关迟滞 V_hyst [V] (开启 = V_off + V_hyst) | Hysteresis [V] */
#define SPEED_POT_MIN_VOLTAGE_V (0.5f) /* 线性起点 V_min [V] | Linear min voltage [V] */
#define SPEED_POT_MAX_VOLTAGE_V (2.5f) /* 线性终点 V_max [V] | Linear max voltage [V] */
#define SPEED_POT_MIN_RPM (30.0f)      /* 电位计最低转速 [rpm] (有感控制没有最低转速限制) | Pot min speed */

#endif /* FOC_CONFIG_H */
