/**
 * \file motor_ctrl.c
 * \brief 有感 FOC 电机控制实现: 状态机 / 电流环快环 / 速度环与位置环慢环 / 编码器校准
 *        Sensor-based FOC controller: state machine, fast current loop, slow speed & position loops,
 *        encoder calibration
 * \layer 控制算法层 (foc/) 顶层 | Top of Control Layer (foc/)
 *
 * 并发规则 | Concurrency rule:
 *   快环独占编码器跟踪、电流环积分器与 Park 变换角; 慢环只写给定、单字节状态号和速度环输出,
 *   切换处理由快环在同一拍完成。 ISR owns the encoder tracking, current PIs and angles; the slow
 *   task writes references, single-byte states and the speed-loop output.
 *
 * 角度 | Angles:
 *   Park 变换用采样时刻的电角度 (编码器跟踪已把角度补到当前时刻); 反 Park 用电压作用时刻的角度
 *   theta + we * 1.5 * Ts (发波在下一个峰值锁存, 作用于再下一个周期)
 *   | Park at the sampling-time angle, inverse Park at the voltage-time angle
 *
 * 静止序列 | Standstill sequence (a module drives the fast loop):
 *   ENC_CALIB: foc_enc_calib_isr() 给出电流矢量角和 d 轴电流给定, 小电流拖动转子校准编码器
 */
#include <string.h>
#include <math.h>
#include "gd32f30x.h"
#include "motor_ctrl.h"
#include "foc_config.h"
#include "foc_math.h"
#include "foc_transform.h"
#include "foc_svpwm.h"
#include "foc_pi.h"
#include "motorCtrlPwm.h"
#include "defines.h"

/* ---- 保护与时序内部常量 | Internal protection & timing constants ---- */
#define MOTOR_CTRL_VBUS_FAULT_CONFIRM_MS (20u)      /* 母线过/欠压去抖 [ms] | Bus fault debounce [ms] */
#define MOTOR_CTRL_PROTECT_GRACE_MS (100u)         /* 上电宽限 [ms] | Startup protection grace [ms] */
#define MOTOR_CTRL_VOLTAGE_DELAY_PWM_PERIODS (1.5f) /* 采样到电压作用中心延迟 [拍] | Voltage delay [ticks] */
#define MOTOR_CTRL_STOP_HOLD_MS (50u)              /* 停转确认时间 [ms] | Standstill confirm time */

/* ---- 编码器校准期间电流环用的保守整定 (安全小电机参数) | Conservative tuning for the encoder calibration ----
 * 校准的零位定位和拖动是电流闭环, PI 增益来自电机参数 (Kp 正比于 L)。换电机开测时 foc_config.h 里的参数
 * 可能差几十倍, Kp 偏大电流环会过冲振荡 -> 过流; 按最小预期电机整定 = 任何电机上都稳定 (响应偏慢,
 * 但零位定位 300 ms 的裕量充足)
 * Kp from a small L is low, so the current loop is stable on any motor */
#define MOTOR_CTRL_CALIB_SAFE_RS_OHM (34e-3f)
#define MOTOR_CTRL_CALIB_SAFE_LD_H (40e-6f)
#define MOTOR_CTRL_CALIB_SAFE_LQ_H (54e-6f)

/* 位置环加速度前馈的转矩常数 | Torque constant for the acceleration feed-forward */
#define MOTOR_CTRL_TORQUE_CONST_NM_PER_A \
    ((float)1.5f * (float)MOTOR_POLE_PAIRS * (float)MOTOR_FLUX_LINKAGE_WB) /* Kt = 1.5 * P * psi_f */

motor_ctrl_t g_motor_ctrl;

/* ========================= 内部工具 | Internal Helpers ========================= */

/* 锁存故障并立即关 PWM (中断与主循环均可调用) | Latch fault & disable PWM atomically */
static void motor_ctrl_trip(motor_ctrl_t *ctrl, uint8_t fault)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    ctrl->fault = (uint8_t)(ctrl->fault | fault);
    motor_ctrl_pwm_disable();
    ctrl->pwm_enabled = 0u;
    ctrl->state = (uint8_t)MOTOR_CTRL_STATE_FAULT;
    __set_PRIMASK(primask);
}

void motor_ctrl_trip_fault(uint8_t fault)
{
    motor_ctrl_trip(&g_motor_ctrl, fault);
}

/* 仅无故障时更新状态号 | Update state if no fault is latched */
static void motor_ctrl_set_state(motor_ctrl_t *ctrl, uint8_t state)
{
    uint32_t primask = __get_PRIMASK();

    __disable_irq();
    if (ctrl->fault == 0u)
    {
        ctrl->state = state;
    }
    __set_PRIMASK(primask);
}

/* 电流环零极点对消整定 | Pole-zero cancellation current PI: Kp = L*wc, Ki = R*wc (wc = 2*pi*bandwidth) */
static void motor_ctrl_tune_current_loop(motor_ctrl_t *ctrl, float rs_ohm, float ld_h, float lq_h)
{
    const float current_bw_rad_s = FOC_TWO_PI * CURRENT_LOOP_BANDWIDTH_HZ;

    foc_pi_set_gains(&ctrl->current_pi_d, ld_h * current_bw_rad_s, rs_ohm * current_bw_rad_s, CONTROL_PWM_PERIOD_S);
    foc_pi_set_gains(&ctrl->current_pi_q, lq_h * current_bw_rad_s, rs_ohm * current_bw_rad_s, CONTROL_PWM_PERIOD_S);
}

/* 按 foc_config.h 的电机参数整定 | Tune from the motor parameters in foc_config.h */
static void motor_ctrl_tune_nominal(motor_ctrl_t *ctrl)
{
    motor_ctrl_tune_current_loop(ctrl, (float)MOTOR_RESISTANCE_OHM, (float)MOTOR_INDUCTANCE_D_H,
                                 (float)MOTOR_INDUCTANCE_Q_H);
}

/* 关输出: 清给定与积分器, 按 foc_config.h 的电机参数恢复电流环整定
 * | PWM off, clear the references and integrators, restore the current-loop tuning */
static void motor_ctrl_output_off(motor_ctrl_t *ctrl)
{
    motor_ctrl_pwm_disable();
    ctrl->pwm_enabled = 0u;
    ctrl->ud = 0.0f;
    ctrl->uq = 0.0f;
    ctrl->id_ref = 0.0f;
    ctrl->iq_ref = 0.0f;
    ctrl->iq_ff_a = 0.0f;
    foc_pi_reset(&ctrl->current_pi_d);
    foc_pi_reset(&ctrl->current_pi_q);
    foc_pi_reset(&ctrl->speed_pi);
    motor_ctrl_tune_nominal(ctrl);
}

/* 1ms 斜坡步进 | 1ms ramp step:
 *   step = rate * Ts_slow,  current = current + clamp(target - current, -step, +step) */
static float motor_ctrl_ramp_step(float current, float target, float accel_rate, float decel_rate)
{
    float step;
    float target_abs = foc_abs(target);
    float current_abs = foc_abs(current);

    if ((target_abs > current_abs) && (current * target >= 0.0f))
    {
        step = accel_rate * CONTROL_TASK_PERIOD_S;
    }
    else
    {
        step = decel_rate * CONTROL_TASK_PERIOD_S;
    }

    if (current < target)
    {
        current += step;
        if (current > target)
        {
            current = target;
        }
    }
    else if (current > target)
    {
        current -= step;
        if (current < target)
        {
            current = target;
        }
    }
    return current;
}

/* 位置给定梯形轨迹发生器 (1ms): 速度上限 POSITION_LOOP_SPEED_LIMIT, 加速度上限 POSITION_LOOP_ACCEL,
 * 按减速度恰好停在目标上, 最后一步不越过目标 (给定能精确落在目标点)
 * | Trapezoidal position reference: limited velocity and acceleration, stops exactly on the target */
static void motor_ctrl_position_profile(motor_ctrl_t *ctrl)
{
    const float vel_max = POSITION_LOOP_SPEED_LIMIT_RPM / 60.0f; /* [rev/s] */
    const float accel = POSITION_LOOP_ACCEL_RPM_PER_S / 60.0f;   /* [rev/s^2] */
    const float ts = CONTROL_TASK_PERIOD_S;
    const float step = 0.5f * accel * ts; /* 半拍速度变化, 见可停速度公式 | Half a tick of velocity change */
    const float remaining = ctrl->position_target_rev - ctrl->position_ref_rev;
    const float abs_remaining = foc_abs(remaining);
    const float vel = ctrl->position_vel_ref_rpm / 60.0f;
    float vel_new;

    if (abs_remaining <= 0.0f)
    {
        ctrl->position_vel_ref_rpm = 0.0f; /* 已在目标点 | Already there */
        return;
    }

    if ((vel * remaining) < 0.0f)
    {
        vel_new = motor_ctrl_ramp_step(vel, 0.0f, accel, accel); /* 背向目标: 先减速到 0 | Moving away: brake */
    }
    else
    {
        /* 可停速度: 从这个速度出发每拍先减 step 再走, 恰好停在目标上的最大速度
         *   v^2/(2a) - v*Ts/2 + v*Ts = |x|  =>  v = sqrt(step^2 + 2*a*|x|) - step
         * 再受速度上限和加速度上限 (|v| + 2*step) 约束
         * | Stoppable speed for the remaining distance, then velocity & acceleration limits */
        const float vel_stop = sqrtf((step * step) + (2.0f * accel * abs_remaining)) - step;
        float vel_des = foc_abs(vel) + (2.0f * step);

        if (vel_des > vel_max)
        {
            vel_des = vel_max;
        }
        if (vel_des > vel_stop)
        {
            vel_des = vel_stop;
        }
        vel_new = (remaining >= 0.0f) ? vel_des : -vel_des;
    }

    /* 这一步会越过目标: 直接走到目标 (不超调) | Never step past the target */
    if ((foc_abs(vel_new) * ts) >= abs_remaining)
    {
        ctrl->position_ref_rev = ctrl->position_target_rev;
        ctrl->position_vel_ref_rpm = 0.0f;
    }
    else
    {
        ctrl->position_ref_rev += vel_new * ts;
        ctrl->position_vel_ref_rpm = vel_new * 60.0f;
    }
}

/* 起动条件: 电角度可信且编码器有读数; 返回 MOTOR_CTRL_REFUSE_xxx | Can the motor start now? */
static uint8_t motor_ctrl_check_start(const motor_ctrl_t *ctrl)
{
    if (ctrl->encoder.calibrated == 0U)
    {
        return MOTOR_CTRL_REFUSE_NOT_CALIBRATED;
    }
    if ((ctrl->encoder.valid == 0U) || (ctrl->encoder.inited == 0U) || (ctrl->encoder.fault != 0U))
    {
        return MOTOR_CTRL_REFUSE_SENSOR;
    }
    return MOTOR_CTRL_REFUSE_NONE;
}

/* 从静止进入 RUN: 关桥臂 -> 清状态 -> 无扰预置 -> 原子提交。编码器电角度已知, 直接闭环, 不用定位和强拖
 * | Enter RUN from standstill: clear, preload bumplessly, commit atomically */
static uint8_t motor_ctrl_start(motor_ctrl_t *ctrl)
{
    const uint8_t refuse = motor_ctrl_check_start(ctrl);
    uint32_t primask;

    ctrl->start_refused = refuse;
    if (refuse != MOTOR_CTRL_REFUSE_NONE)
    {
        ctrl->target_speed_rpm = 0;
        return 0u;
    }

    motor_ctrl_output_off(ctrl);

    ctrl->stop_ms = 0u;
    ctrl->following_ms = 0u;
    ctrl->overcurrent_count = 0u;
    ctrl->speed_ref_rpm = ctrl->speed_rpm;              /* 转速给定从实测转速起步 | bumpless */
    ctrl->speed_cmd_prev_rpm = ctrl->speed_rpm;
    ctrl->position_ref_rev = ctrl->position_rev;        /* 位置轨迹从实测位置、实测转速起步 | bumpless */
    ctrl->position_vel_ref_rpm = ctrl->speed_rpm;       /* (目标 position_target_rev 由 motor_ctrl_set_position 给定) */
    ctrl->state_prev = (uint8_t)MOTOR_CTRL_STATE_RUN;

    primask = __get_PRIMASK();
    __disable_irq();
    if (ctrl->fault == 0u)
    {
        ctrl->pwm_enabled = 1u;
        motor_ctrl_pwm_enable();
        ctrl->state = (uint8_t)MOTOR_CTRL_STATE_RUN;
    }
    __set_PRIMASK(primask);
    return (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_RUN) ? 1u : 0u;
}

/* ========================= 对外接口 | Public API ========================= */

void motor_ctrl_init(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    const float max_duty = motor_ctrl_pwm_get_max_duty();

    memset((void *)ctrl, 0, sizeof(motor_ctrl_t));
    ctrl->state = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    ctrl->state_prev = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    ctrl->task_divider_period = (uint16_t)PWM_PERIODS_PER_MS;
    ctrl->control_mode = (uint8_t)MOTOR_CTRL_MODE_SPEED;

    /* 线性调制区上限 | Linear voltage limit ratio: |u|max / vbus = (2*max_duty - 1) / sqrt(3) */
    if ((max_duty > 0.5f) && (max_duty <= 1.0f))
    {
        ctrl->max_voltage_ratio = (2.0f * max_duty - 1.0f) * FOC_SQRT3_INV;
    }
    else
    {
        ctrl->max_voltage_ratio = FOC_SQRT3_INV;
    }

    motor_ctrl_tune_nominal(ctrl);
    foc_pi_set_gains(&ctrl->speed_pi, SPEED_LOOP_KP_A_PER_RPM, SPEED_LOOP_KI_A_PER_RPM_S, CONTROL_TASK_PERIOD_S);

    /* 编码器跟踪与校准 | Encoder tracking and calibration */
    foc_enc_init(&ctrl->encoder);
    foc_enc_calib_init(&ctrl->enc_calib);
}

void motor_ctrl_set_target(int32_t target_rpm)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    const int32_t speed_limit = (int32_t)SPEED_MAX_RPM;

    if (target_rpm > speed_limit)
    {
        target_rpm = speed_limit;
    }
    else if (target_rpm < -speed_limit)
    {
        target_rpm = -speed_limit;
    }
    if ((target_rpm != 0) && (target_rpm < (int32_t)SPEED_MIN_RPM) && (target_rpm > -(int32_t)SPEED_MIN_RPM))
    {
        target_rpm = 0; /* 低于最小转速按停机处理 | Below the minimum speed: stop */
    }
    ctrl->control_mode = (uint8_t)MOTOR_CTRL_MODE_SPEED;
    ctrl->target_speed_rpm = target_rpm;

    if ((ctrl->state == (uint8_t)MOTOR_CTRL_STATE_IDLE) && (target_rpm != 0))
    {
        (void)motor_ctrl_start(ctrl);
    }
}

int32_t motor_ctrl_get_target(void) { return g_motor_ctrl.target_speed_rpm; }

void motor_ctrl_stop(void)
{
    /* 两种模式下都是: 回到速度模式、给定 0, 慢环把转速斜坡到 0 后关 PWM | Ramp to zero, then PWM off */
    g_motor_ctrl.control_mode = (uint8_t)MOTOR_CTRL_MODE_SPEED;
    g_motor_ctrl.target_speed_rpm = 0;
}

uint8_t motor_ctrl_set_position(float target_rev)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    const float limit = POSITION_TARGET_LIMIT_REV;

    if (target_rev > limit)
    {
        target_rev = limit;
    }
    else if (target_rev < -limit)
    {
        target_rev = -limit;
    }
    ctrl->position_target_rev = target_rev;
    ctrl->control_mode = (uint8_t)MOTOR_CTRL_MODE_POSITION;
    ctrl->target_speed_rpm = 0; /* 位置模式下转速给定不用 | Not used in position mode */

    if (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_IDLE)
    {
        return motor_ctrl_start(ctrl);
    }
    return 1u; /* 运行中切入: 位置轨迹从实测位置和转速接着走 (见慢环) | bumpless while running */
}

float motor_ctrl_get_position(void) { return g_motor_ctrl.position_rev; }

void motor_ctrl_set_position_zero(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;

    /* 位置给定 / 目标随零点平移, 电机不动作 | Shift the references with the zero, the motor does not move */
    ctrl->position_target_rev -= ctrl->position_rev;
    ctrl->position_ref_rev -= ctrl->position_rev;
    ctrl->speed_cmd_prev_rpm = ctrl->speed_rpm;
    foc_enc_reset_position(&ctrl->encoder);
}

uint8_t motor_ctrl_clear_fault(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    uint32_t primask = __get_PRIMASK();
    uint8_t had_fault;

    /* 静止序列未正常收尾 (如快环跳闸后直接清障): 先收尾并恢复整定 | Finish a dangling sequence */
    if (foc_enc_calib_is_active(&ctrl->enc_calib) != 0u)
    {
        foc_enc_calib_stop(&ctrl->enc_calib);
        motor_ctrl_output_off(ctrl);
    }

    __disable_irq();
    had_fault = (ctrl->fault != 0u) ? 1u : 0u;
    if (ctrl->pwm_enabled != 0u)
    {
        motor_ctrl_pwm_disable();
        ctrl->pwm_enabled = 0u;
    }
    ctrl->fault = 0u;
    ctrl->target_speed_rpm = 0;
    ctrl->control_mode = (uint8_t)MOTOR_CTRL_MODE_SPEED;
    ctrl->state = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    if (ctrl->encoder.fault != 0U)
    {
        ctrl->encoder.inited = 0U; /* 下一帧有效数据重新建立位置 | Re-establish the position on the next valid frame */
    }
    ctrl->encoder.fault = 0U; /* 编码器故障也是锁存的, 一并清 | Clear the latched encoder fault too */
    ctrl->encoder.consec_invalid = 0U;
    __set_PRIMASK(primask);
    return had_fault;
}

uint8_t motor_ctrl_get_state(void) { return g_motor_ctrl.state; }
uint8_t motor_ctrl_get_fault(void) { return g_motor_ctrl.fault; }
uint8_t motor_ctrl_is_running(void) { return (g_motor_ctrl.pwm_enabled != 0u) ? 1u : 0u; }
uint8_t motor_ctrl_get_mode(void) { return g_motor_ctrl.control_mode; }
int32_t motor_ctrl_get_speed_rpm(void) { return (int32_t)g_motor_ctrl.speed_rpm; }
float motor_ctrl_get_vbus(void) { return g_motor_ctrl.vbus; }
float motor_ctrl_get_id(void) { return g_motor_ctrl.id; }
float motor_ctrl_get_iq(void) { return g_motor_ctrl.iq; }
uint8_t motor_ctrl_get_tick(void) { return g_motor_ctrl.tick; }

void motor_ctrl_set_feedback(float ia, float ib, float ic, float vbus, uint16_t encoder_raw,
                             uint8_t encoder_valid, uint8_t encoder_roll)
{
    g_motor_ctrl.ia = ia;
    g_motor_ctrl.ib = ib;
    g_motor_ctrl.ic = ic;
    g_motor_ctrl.vbus = vbus;
    g_motor_ctrl.encoder_raw = encoder_raw;
    g_motor_ctrl.encoder_valid = encoder_valid;
    g_motor_ctrl.encoder_roll = encoder_roll;
}

/* ========================= 静止序列 | Standstill sequences ========================= */

/* 进入静止序列的公共部分: 关桥臂 -> 清状态 -> 保守整定 -> 原子提交
 * | Common entry of a standstill sequence: clear, conservative tuning, commit atomically */
static uint8_t motor_ctrl_sequence_enter(motor_ctrl_t *ctrl, uint8_t new_state)
{
    uint32_t primask;

    motor_ctrl_output_off(ctrl);
    ctrl->stop_ms = 0u;
    ctrl->following_ms = 0u;
    ctrl->overcurrent_count = 0u;
    ctrl->speed_ref_rpm = 0.0f;
    ctrl->control_mode = (uint8_t)MOTOR_CTRL_MODE_SPEED;
    ctrl->state_prev = new_state;

    /* 电流环按安全小电机参数保守整定 (见 MOTOR_CTRL_CALIB_SAFE_xxx) | Conservative current-loop tuning */
    motor_ctrl_tune_current_loop(ctrl, MOTOR_CTRL_CALIB_SAFE_RS_OHM, MOTOR_CTRL_CALIB_SAFE_LD_H,
                                 MOTOR_CTRL_CALIB_SAFE_LQ_H);

    primask = __get_PRIMASK();
    __disable_irq();
    if (ctrl->fault == 0u)
    {
        ctrl->pwm_enabled = 1u;
        motor_ctrl_pwm_enable();
        ctrl->state = new_state;
    }
    __set_PRIMASK(primask);
    return (ctrl->state == new_state) ? 1u : 0u;
}

/* 停机条件: IDLE、无故障、无转速指令 | Idle, no fault, no motion command */
static uint8_t motor_ctrl_sequence_allowed(const motor_ctrl_t *ctrl)
{
    return ((ctrl->state == (uint8_t)MOTOR_CTRL_STATE_IDLE) && (ctrl->fault == 0u) &&
            (ctrl->target_speed_rpm == 0) && (ctrl->pwm_enabled == 0u))
               ? 1u
               : 0u;
}

/* ---- 编码器校准 | Encoder calibration ---- */

uint8_t motor_ctrl_encoder_calibrate_start(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;

    if ((foc_enc_calib_start(&ctrl->enc_calib, &ctrl->encoder) == 0u) || (motor_ctrl_sequence_allowed(ctrl) == 0u))
    {
        return 0u;
    }
    return motor_ctrl_sequence_enter(ctrl, (uint8_t)MOTOR_CTRL_STATE_ENC_CALIB);
}

void motor_ctrl_encoder_calibrate_abort(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;

    if (foc_enc_calib_is_active(&ctrl->enc_calib) == 0u)
    {
        return;
    }
    foc_enc_calib_stop(&ctrl->enc_calib);
    motor_ctrl_output_off(ctrl);
    motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_IDLE);
}

uint8_t motor_ctrl_encoder_calibrate_get_state(void)
{
    return g_motor_ctrl.enc_calib.state;
}

uint8_t motor_ctrl_is_calibrated(void)
{
    return g_motor_ctrl.encoder.calibrated;
}

/* ========================= 快环 (20kHz ISR) | Fast Loop ========================= */

void motor_ctrl_isr(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    foc_alpha_beta_t i_alpha_beta;
    foc_alpha_beta_t u_alpha_beta;
    foc_dq_t i_dq;
    foc_dq_t u_dq;
    foc_svpwm_t svpwm;
    float sin_theta;
    float cos_theta;
    float sin_out_theta;
    float cos_out_theta;
    float theta = 0.0f;
    float theta_out;
    float max_voltage;
    float max_uq;

    /* 1) 软件过流检测 (连续 N 拍确认) | Software overcurrent check */
    if (ctrl->pwm_enabled != 0u)
    {
        if ((foc_abs(ctrl->ia) > PROTECT_OVERCURRENT_TRIP_A) || (foc_abs(ctrl->ib) > PROTECT_OVERCURRENT_TRIP_A) ||
            (foc_abs(ctrl->ic) > PROTECT_OVERCURRENT_TRIP_A))
        {
            if (++ctrl->overcurrent_count >= PROTECT_OVERCURRENT_CONFIRM_COUNT)
            {
                motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_OVERCURRENT);
            }
        }
        else
        {
            ctrl->overcurrent_count = 0u;
        }
    }

    /* 2) 编码器跟踪 (停机时也跟踪, 转速 / 位置保持新鲜) | Encoder tracking, also while idle */
    foc_enc_update(&ctrl->encoder, ctrl->encoder_raw, ctrl->encoder_valid, ctrl->encoder_roll);
    ctrl->speed_rpm = ctrl->encoder.speed_rpm;
    ctrl->position_rev = ctrl->encoder.position_rev;

    /* 3) 桥臂关断输出 50% 零矢量, 桥臂使能执行 FOC 控制 | Bridge off -> 50% duty, else run FOC */
    if (ctrl->pwm_enabled == 0u)
    {
        ctrl->overcurrent_count = 0u;
        ctrl->id = 0.0f;
        ctrl->iq = 0.0f;
        ctrl->ud = 0.0f;
        ctrl->uq = 0.0f;
        svpwm.duty[0] = 0.5f;
        svpwm.duty[1] = 0.5f;
        svpwm.duty[2] = 0.5f;
        motor_ctrl_pwm_generate(svpwm.duty);
    }
    else
    {
        /* 4) 状态切换 (清电流环积分器) 与编码器故障 | State change & encoder loss */
        if (ctrl->state != ctrl->state_prev)
        {
            foc_pi_reset(&ctrl->current_pi_d);
            foc_pi_reset(&ctrl->current_pi_q);
            ctrl->state_prev = ctrl->state;
        }
        if (ctrl->encoder.fault != 0U)
        {
            motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_SENSOR); /* 电流环用的角度不可信, 立即关输出 | Angle lost */
        }

        /* 5) Clarke 变换 | Clarke transform */
        foc_clarke_transform(ctrl->ia, ctrl->ib, ctrl->ic, &i_alpha_beta);

        /* 6) 角度与电流给定选择 | Select the control angle & current references */
        switch (ctrl->state)
        {
        case (uint8_t)MOTOR_CTRL_STATE_RUN:
            /* 闭环: 编码器电角度 (已补偿到采样时刻), id = 0, iq 来自慢环速度环
             * | Closed loop: encoder angle, iq from the slow speed loop */
            theta = ctrl->encoder.theta_e_rad;
            ctrl->id_ref = CURRENT_LOOP_D_REF_A;
            break;

        case (uint8_t)MOTOR_CTRL_STATE_ENC_CALIB:
            /* 校准: 电流矢量由校准模块给定, 慢速拖动不需要延迟补偿 | Calibration drag */
            foc_enc_calib_isr(&ctrl->enc_calib, &ctrl->encoder);
            theta = foc_wrap_2pi(ctrl->enc_calib.theta_cmd);
            ctrl->id_ref = ctrl->enc_calib.id_ref;
            ctrl->iq_ref = 0.0f;
            break;

        default:
            theta = ctrl->encoder.theta_e_rad;
            break;
        }

        /* 7) Park 变换 (采样时刻角) | Park transform at the sampling-time angle */
        foc_sincos(theta, &sin_theta, &cos_theta);
        foc_park_transform(&i_alpha_beta, sin_theta, cos_theta, &i_dq);
        ctrl->id = i_dq.d;
        ctrl->iq = i_dq.q;
        ctrl->theta_e_rad = theta;

        /* 电流环 PI + 圆形电压限幅 (d 轴优先) | Current PI + circular voltage limit (d-axis priority):
         *    |ud| <= u_max,  |uq| <= sqrt(u_max^2 - ud^2),  u_max = vbus * max_voltage_ratio */
        max_voltage = ctrl->vbus * ctrl->max_voltage_ratio;
        u_dq.d = foc_pi_run(&ctrl->current_pi_d, ctrl->id_ref - i_dq.d, max_voltage, -max_voltage);
        max_uq = sqrtf((max_voltage - u_dq.d) * (max_voltage + u_dq.d));
        u_dq.q = foc_pi_run(&ctrl->current_pi_q, ctrl->iq_ref - i_dq.q, max_uq, -max_uq);
        ctrl->ud = u_dq.d;
        ctrl->uq = u_dq.q;

        /* 8) 反 Park (电压作用时刻角) + SVPWM 发波 | Inv-Park at the voltage-time angle + SVPWM */
        if (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_RUN)
        {
            theta_out = theta + ctrl->encoder.omega_e_rad_s * MOTOR_CTRL_VOLTAGE_DELAY_PWM_PERIODS * CONTROL_PWM_PERIOD_S;
        }
        else
        {
            theta_out = theta; /* 校准是慢速拖动 | The calibration drag is slow */
        }
        foc_sincos(theta_out, &sin_out_theta, &cos_out_theta);
        foc_inverse_park_transform(&u_dq, sin_out_theta, cos_out_theta, &u_alpha_beta);
        foc_svpwm_calculate_duty(u_alpha_beta.alpha, u_alpha_beta.beta, ctrl->vbus, &svpwm);
        motor_ctrl_pwm_generate(svpwm.duty);
    }

    /* 9) 1ms 节拍 | 1ms tick */
    if (++ctrl->task_divider_count >= ctrl->task_divider_period)
    {
        ctrl->task_divider_count = 0u;
        ctrl->tick = (uint8_t)(ctrl->tick + 1u);
    }
}

/* ========================= 慢环 (1ms 主循环) | Slow Loop ========================= */

/* 母线过/欠压保护 (桥臂使能且过上电宽限期后检测) | Bus over/under-voltage protection */
static void motor_ctrl_protect_task_1ms(motor_ctrl_t *ctrl)
{
    if (ctrl->protect_grace_ms < MOTOR_CTRL_PROTECT_GRACE_MS)
    {
        ctrl->protect_grace_ms++;
        return;
    }

    if (ctrl->pwm_enabled == 0u)
    {
        ctrl->overvoltage_count = 0u;
        ctrl->undervoltage_count = 0u;
        return;
    }

    if (ctrl->vbus > PROTECT_OVERVOLTAGE_V)
    {
        if (++ctrl->overvoltage_count >= MOTOR_CTRL_VBUS_FAULT_CONFIRM_MS)
        {
            motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_OVERVOLTAGE);
        }
    }
    else
    {
        ctrl->overvoltage_count = 0u;
    }

    if (ctrl->vbus < PROTECT_UNDERVOLTAGE_V)
    {
        if (++ctrl->undervoltage_count >= MOTOR_CTRL_VBUS_FAULT_CONFIRM_MS)
        {
            motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_UNDERVOLTAGE);
        }
    }
    else
    {
        ctrl->undervoltage_count = 0u;
    }
}

/* RUN 态 1ms: 位置轨迹 -> 位置环 P -> 转速斜坡 -> 速度环 PI; 停机时斜坡到 0 后关输出
 * | RUN (1 ms): position profile, position P, speed ramp, speed PI; stop by ramping to zero */
static void motor_ctrl_run_task_1ms(motor_ctrl_t *ctrl)
{
    const uint8_t is_position = (ctrl->control_mode == (uint8_t)MOTOR_CTRL_MODE_POSITION) ? 1u : 0u;
    const uint8_t stop_requested = ((is_position == 0u) && (ctrl->target_speed_rpm == 0)) ? 1u : 0u;
    const float speed = ctrl->speed_rpm;
    const float iq_limit = SPEED_LOOP_OUTPUT_LIMIT_A;
    float speed_cmd_rpm;
    float iq_ff = 0.0f;

    if (is_position != 0u)
    {
        const float position = ctrl->position_rev;

        /* 位置给定轨迹 (速度限 / 加速度限 / 减速曲线), 其速度直接前馈到转速指令
         * | Trapezoidal position reference; its velocity feeds forward to the speed command */
        motor_ctrl_position_profile(ctrl);
        speed_cmd_rpm = (POSITION_LOOP_VEL_FF * ctrl->position_vel_ref_rpm) +
                        (POSITION_LOOP_KP_PER_S * (ctrl->position_ref_rev - position) * 60.0f);
        speed_cmd_rpm = foc_clamp(speed_cmd_rpm, -POSITION_LOOP_SPEED_LIMIT_RPM, POSITION_LOOP_SPEED_LIMIT_RPM);

#if (POSITION_LOOP_ACCEL_FF_ENABLE != 0)
        if (MOTOR_ROTOR_INERTIA_KG_M2 > 0.0f)
        {
            /* 加速度前馈: T = J * alpha, iq_ff = T / Kt (alpha 由转速指令的一阶差分得到, 限幅)
             * | Acceleration feed-forward: iq = J * alpha / Kt */
            const float accel_rpm_s = foc_clamp((speed_cmd_rpm - ctrl->speed_cmd_prev_rpm) * (1.0f / CONTROL_TASK_PERIOD_S),
                                                -POSITION_LOOP_ACCEL_RPM_PER_S, POSITION_LOOP_ACCEL_RPM_PER_S);

            iq_ff = MOTOR_ROTOR_INERTIA_KG_M2 * (FOC_TWO_PI * accel_rpm_s / 60.0f) / MOTOR_CTRL_TORQUE_CONST_NM_PER_A;
        }
#endif

        /* 跟随误差保护: 实际位置落后轨迹给定太多 (堵转 / 失步) | Following-error protection */
        if (foc_abs(ctrl->position_ref_rev - position) > POSITION_LOOP_FOLLOWING_ERROR_REV)
        {
            if (++ctrl->following_ms >= POSITION_LOOP_FOLLOWING_ERROR_MS)
            {
                motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_FOLLOWING);
                return;
            }
        }
        else
        {
            ctrl->following_ms = 0u;
        }
    }
    else
    {
        /* 速度模式: 位置轨迹跟随实测位置和转速, 运行中切入位置模式时无突跳
         * | Speed mode: the profile tracks the measured position & speed (bumpless mode change) */
        speed_cmd_rpm = (float)ctrl->target_speed_rpm;
        ctrl->position_ref_rev = ctrl->position_rev;
        ctrl->position_vel_ref_rpm = speed;
        ctrl->following_ms = 0u;
    }
    ctrl->speed_cmd_rpm = speed_cmd_rpm;
    ctrl->speed_cmd_prev_rpm = speed_cmd_rpm;

    /* 转速给定: 速度模式做斜坡; 位置模式的位置环输出已经是平滑的轨迹速度 (+ 比例修正), 再限斜率只会
     * 增加滞后, 直接给速度环 | Speed reference: ramped in speed mode, passed straight through in position mode */
    if (is_position != 0u)
    {
        ctrl->speed_ref_rpm = speed_cmd_rpm;
    }
    else
    {
        ctrl->speed_ref_rpm = motor_ctrl_ramp_step(ctrl->speed_ref_rpm, speed_cmd_rpm,
                                                   SPEED_ACCELERATION_RPM_PER_S, SPEED_DECELERATION_RPM_PER_S);
    }

    /* 停机: 给定和实测转速都到 0, 稳住一小段时间后关输出回 IDLE | Stop: at zero, hold, then PWM off */
    if ((stop_requested != 0u) && (ctrl->speed_ref_rpm == 0.0f) && (foc_abs(speed) < SPEED_STOP_RPM))
    {
        if (++ctrl->stop_ms >= MOTOR_CTRL_STOP_HOLD_MS)
        {
            motor_ctrl_output_off(ctrl);
            motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_IDLE);
            return;
        }
    }
    else
    {
        ctrl->stop_ms = 0u;
    }

    /* 速度环 PI: iq_ref = PI(speed_ref - speed), 位置模式再加加速度前馈。foc_pi_run 的限幅参数是 (上限, 下限)
     * | Speed PI (+ accel FF); the limits are passed as (max, min) */
    ctrl->iq_ref = foc_pi_run(&ctrl->speed_pi, ctrl->speed_ref_rpm - speed, iq_limit, -iq_limit);
    if (iq_ff != 0.0f)
    {
        ctrl->iq_ref = foc_clamp(ctrl->iq_ref + iq_ff, -iq_limit, iq_limit);
    }
    ctrl->iq_ff_a = iq_ff;
}

void motor_ctrl_task(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;

    if (ctrl->tick == ctrl->last_tick)
    {
        return;
    }
    ctrl->last_tick = ctrl->tick;

    /* 256ms 平均 (诊断) | 256 ms means for diagnostics */
    ctrl->diag_id_acc += ctrl->id;
    ctrl->diag_iq_acc += ctrl->iq;
    ctrl->diag_speed_acc += ctrl->speed_rpm;
    if (++ctrl->diag_n >= 256u)
    {
        ctrl->id_avg = ctrl->diag_id_acc * (1.0f / 256.0f);
        ctrl->iq_avg = ctrl->diag_iq_acc * (1.0f / 256.0f);
        ctrl->speed_avg_rpm = ctrl->diag_speed_acc * (1.0f / 256.0f);
        ctrl->diag_id_acc = 0.0f;
        ctrl->diag_iq_acc = 0.0f;
        ctrl->diag_speed_acc = 0.0f;
        ctrl->diag_n = 0u;
    }

    motor_ctrl_protect_task_1ms(ctrl);

    /* 校准被快环跳闸 (过流等) 打断: 状态机已被切到 FAULT, 让校准模块同步收尾并恢复整定
     * | A calibration interrupted by a fast-loop trip: finish and restore the tuning */
    if ((ctrl->state != (uint8_t)MOTOR_CTRL_STATE_ENC_CALIB) && (foc_enc_calib_is_active(&ctrl->enc_calib) != 0u))
    {
        foc_enc_calib_stop(&ctrl->enc_calib);
        motor_ctrl_output_off(ctrl);
    }

    if (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_FAULT)
    {
        return;
    }

    /* 编码器读数丢失 (快环只在桥臂使能时跳闸): 停机状态也报故障, 起动前必须先排除并清障
     * | Encoder lost while idle: latch it as well (the fast loop trips only while enabled) */
    if (ctrl->encoder.fault != 0U)
    {
        motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_SENSOR);
        return;
    }

    switch (ctrl->state)
    {
    case (uint8_t)MOTOR_CTRL_STATE_IDLE:
        break;

    case (uint8_t)MOTOR_CTRL_STATE_ENC_CALIB:
        /* 推进校准状态机; 结束后关输出回 IDLE, 成功就把结果交给编码器跟踪
         * | Advance the calibration; on success apply it to the encoder tracking */
        foc_enc_calib_task_1ms(&ctrl->enc_calib, &ctrl->encoder, (ctrl->target_speed_rpm != 0) ? 1u : 0u);
        if (foc_enc_calib_is_active(&ctrl->enc_calib) == 0u)
        {
            motor_ctrl_output_off(ctrl);
            if (ctrl->enc_calib.state == (uint8_t)FOC_ENC_CALIB_DONE)
            {
                uint32_t primask = __get_PRIMASK();

                /* 三个参数作为一个整体交给快环 | Hand the three values to the ISR as one update */
                __disable_irq();
                foc_enc_set_calibration(&ctrl->encoder, ctrl->enc_calib.pole_pairs, ctrl->enc_calib.direction,
                                        ctrl->enc_calib.offset_rad);
                __set_PRIMASK(primask);
            }
            motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_IDLE);
        }
        break;

    case (uint8_t)MOTOR_CTRL_STATE_RUN:
        motor_ctrl_run_task_1ms(ctrl);
        break;

    default:
        motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_SENSOR);
        break;
    }
}
