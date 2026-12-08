/**
 * \file motor_ctrl.c
 * \brief 无感 FOC 电机控制实现: 状态机 / 电流环快环 / 速度环慢环 / 双 DQ 投影切换
 *        Sensorless FOC controller: state machine, fast current loop, 1ms speed loop & dual-DQ projection
 * \layer 控制算法层 (foc/) 顶层 | Top of Control Layer (foc/)
 *
 * 并发规则 | Concurrency rule:
 *   快环独占观测器、电流环积分器与开环角; 慢环只写单字节状态/阶段号, 切换处理由快环在同一拍完成。
 *   ISR owns observer, current PIs and open-loop angle; slow task writes single-byte state/stage only.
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
#include "foc_smo.h"
#include "foc_if.h"
#include "motorCtrlPwm.h"
#include "defines.h"

/* ---- 保护与时序内部常量 | Internal protection & timing constants ---- */
#define MOTOR_CTRL_VBUS_FAULT_CONFIRM_MS (20u)      /* 母线过/欠压去抖 [ms] | Bus fault debounce [ms] */
#define MOTOR_CTRL_LOST_SYNC_SPEED_RATIO (0.5f)     /* 闭环失步转速比阈值 | Closed-loop lost-sync ratio */
#define MOTOR_CTRL_LOST_SYNC_CONFIRM_MS (200u)      /* 闭环失步确认 [ms] | Lost-sync confirm [ms] */
#define MOTOR_CTRL_PROTECT_GRACE_MS (100u)          /* 上电宽限 [ms] | Startup protection grace [ms] */
#define MOTOR_CTRL_VOLTAGE_DELAY_PWM_PERIODS (1.5f) /* 采样到电压作用中心延迟 [拍] | Voltage delay [ticks] */
#define MOTOR_CTRL_DECELERATION_SETTLE_MS (100u)    /* 停机转开环前稳速时间 [ms] | Pre-decel settle [ms] */
#define MOTOR_CTRL_ELEC_SPEED_TO_RPM (60.0f / (FOC_TWO_PI * (float)MOTOR_POLE_PAIRS)) /* we [rad/s] -> n [rpm] */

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

/* 开环 -> 闭环双 DQ 轴投影切换 (仅快环调用) | Dual-DQ projection switch (fast loop only):
 *   delta_i = wrap(theta_ol - theta_s),   (id', iq')       = rot(delta_i) * (id_ol, iq_ol)
 *   delta_u = wrap(theta_ol - theta_smo), (ud_int', uq_int') = rot(delta_u) * (ud_int, uq_int)
 *   a_id    = |id' - CURRENT_LOOP_D_REF_A| / (IF_SWITCH_ID_RAMP_MS * Ts_slow) */
static void motor_ctrl_switch_to_closedloop(motor_ctrl_t *ctrl)
{
    const float theta_openloop = ctrl->if_ctrl.theta_openloop;
    const float theta_voltage = ctrl->observer.theta;
    const float theta_sample = theta_voltage - ctrl->observer.omega_e * MOTOR_CTRL_VOLTAGE_DELAY_PWM_PERIODS * CONTROL_PWM_PERIOD_S;
    foc_dq_t current_ref;
    foc_dq_t voltage_integral;
    float delta;
    float sin_delta;
    float cos_delta;

    /* 1) 电流给定投影至采样时刻转子坐标系 | Project current reference to sample-time rotor frame */
    delta = foc_wrap_plus_minus_pi(theta_openloop - theta_sample);
    foc_sincos(delta, &sin_delta, &cos_delta);
    current_ref.d = ctrl->if_ctrl.id_ref;
    current_ref.q = ctrl->if_ctrl.iq_ref;
    foc_rotate_dq(&current_ref, sin_delta, cos_delta, &current_ref);
    ctrl->id_ref = current_ref.d;
    ctrl->iq_ref = current_ref.q;

    /* 记录投影 d 轴电流并计算递减斜率 | Record projected Id and ramp slope */
    ctrl->if_ctrl.switch_id_a = current_ref.d;
    ctrl->if_ctrl.id_ramp_a_per_s = foc_abs(current_ref.d - CURRENT_LOOP_D_REF_A) / ((float)IF_SWITCH_ID_RAMP_MS * CONTROL_TASK_PERIOD_S);

    /* 2) 电流环电压积分器投影至电压作用坐标系 | Project current-PI integrators to voltage-time frame */
    delta = foc_wrap_plus_minus_pi(theta_openloop - theta_voltage);
    foc_sincos(delta, &sin_delta, &cos_delta);
    voltage_integral.d = ctrl->current_pi_d.integral;
    voltage_integral.q = ctrl->current_pi_q.integral;
    foc_rotate_dq(&voltage_integral, sin_delta, cos_delta, &voltage_integral);
    foc_pi_set_integral(&ctrl->current_pi_d, voltage_integral.d);
    foc_pi_set_integral(&ctrl->current_pi_q, voltage_integral.q);

    /* 3) 速度环无扰预置 | Bumpless speed-loop preload */
    foc_pi_reset(&ctrl->speed_pi);
    foc_pi_set_integral(&ctrl->speed_pi, current_ref.q);
    ctrl->speed_ref_rpm = ctrl->observer.omega_e * MOTOR_CTRL_ELEC_SPEED_TO_RPM;

    /* 4) 切入闭环 | Enter RUN state */
    ctrl->if_ctrl.stage = FOC_IF_STAGE_DONE;
    motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_RUN);
}

/* 逆变器死区与管压降误差补偿 (供 SMO 输入) | Inverter dead-time & Vdrop compensation for SMO:
 *   dV = Vbus * t_dead * f_pwm + V_drop
 *   u_alpha_act = u_alpha - dV * (sa - (sa+sb+sc)/3),  u_beta_act = u_beta - dV * (sb - sc) / sqrt(3) */
static void motor_ctrl_calculate_applied_voltage(const motor_ctrl_t *ctrl, float u_alpha, float u_beta,
                                                 float *u_alpha_applied, float *u_beta_applied)
{
    const float error_voltage = ctrl->vbus * (SMO_DEADTIME_COMP_S * (float)PWM_FREQUENCY_HZ) + SMO_VOLT_DROP_COMP_V;
    const float sign_a = (ctrl->ia >= 0.0f) ? 1.0f : -1.0f;
    const float sign_b = (ctrl->ib >= 0.0f) ? 1.0f : -1.0f;
    const float sign_c = (ctrl->ic >= 0.0f) ? 1.0f : -1.0f;

    *u_alpha_applied = u_alpha - error_voltage * (sign_a - (sign_a + sign_b + sign_c) * FOC_ONE_THIRD);
    *u_beta_applied = u_beta - error_voltage * ((sign_b - sign_c) * FOC_SQRT3_INV);
}

/* 坐标系旋转 -90 deg 时同步旋转电流环积分器 | Rotate current-PI integrators by -90 deg:
 *   (vd', vq') = (-vq, vd) */
static void motor_ctrl_rotate_current_pi_minus_90deg(foc_pi_t *pi_d, foc_pi_t *pi_q)
{
    float integral_d = pi_d->integral;
    float integral_q = pi_q->integral;

    pi_d->integral = -integral_q;
    pi_q->integral = integral_d;
}

/* 快环响应慢环状态/阶段切换 | Handle state & IF stage transitions in fast loop */
static void motor_ctrl_process_state_switch(motor_ctrl_t *ctrl)
{
    if (ctrl->state != ctrl->state_prev)
    {
        if (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_DECELERATION)
        {
            foc_if_start_deceleration(&ctrl->if_ctrl, ctrl->observer.theta, ctrl->observer.omega_e * MOTOR_CTRL_ELEC_SPEED_TO_RPM);
        }
        ctrl->state_prev = ctrl->state;
    }

    if (ctrl->if_ctrl.stage != ctrl->stage_prev)
    {
        if (ctrl->if_ctrl.stage == FOC_IF_STAGE_RAMP)
        {
            foc_if_enter_ramp(&ctrl->if_ctrl);
        }
        if (ctrl->if_ctrl.stage == FOC_IF_STAGE_SWITCH)
        {
            motor_ctrl_switch_to_closedloop(ctrl);
        }
        if (((ctrl->stage_prev == FOC_IF_STAGE_ALIGN) && (ctrl->if_ctrl.stage == FOC_IF_STAGE_RAMP)) ||
            (ctrl->if_ctrl.stage == FOC_IF_STAGE_DECELERATION))
        {
            motor_ctrl_rotate_current_pi_minus_90deg(&ctrl->current_pi_d, &ctrl->current_pi_q);
        }
        ctrl->stage_prev = (uint8_t)ctrl->if_ctrl.stage;
    }
}

static void motor_ctrl_return_to_idle(motor_ctrl_t *ctrl)
{
    motor_ctrl_pwm_disable();
    ctrl->pwm_enabled = 0u;
    motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_IDLE);
}

/* 起动初始化 (关桥臂 -> 清状态 -> 原子提交) | Prepare & start motor safely */
static void motor_ctrl_start(motor_ctrl_t *ctrl, uint8_t position_known)
{
    float held_theta = ctrl->if_ctrl.theta_openloop + ctrl->if_ctrl.direction * FOC_HALF_PI;
    float direction = (ctrl->target_speed_rpm > 0) ? 1.0f : -1.0f;
    uint8_t new_state;
    uint32_t primask;

    motor_ctrl_pwm_disable();
    ctrl->pwm_enabled = 0u;

    ctrl->id_ref = 0.0f;
    ctrl->iq_ref = 0.0f;
    ctrl->speed_ref_rpm = 0.0f;
    ctrl->lost_sync_ms = 0u;
    ctrl->settle_ms = 0u;
    ctrl->overcurrent_count = 0u;
    ctrl->ualpha_output = 0.0f;
    ctrl->ubeta_output = 0.0f;
    ctrl->ualpha_applied = 0.0f;
    ctrl->ubeta_applied = 0.0f;
    foc_pi_reset(&ctrl->current_pi_d);
    foc_pi_reset(&ctrl->current_pi_q);
    foc_pi_reset(&ctrl->speed_pi);

    if (position_known != 0u)
    {
        foc_if_restart(&ctrl->if_ctrl, direction, held_theta);
        foc_smo_reset(&ctrl->observer);
        ctrl->observer.theta_pll = held_theta;
        ctrl->observer.theta = held_theta;
        new_state = (uint8_t)MOTOR_CTRL_STATE_RAMP;
    }
    else
    {
        foc_if_start(&ctrl->if_ctrl, direction);
        foc_smo_reset(&ctrl->observer);
        ctrl->observer.theta_pll = 0.0f;
        ctrl->observer.theta = 0.0f;
        new_state = (uint8_t)MOTOR_CTRL_STATE_ALIGN;
    }
    ctrl->state_prev = new_state;
    ctrl->stage_prev = (uint8_t)ctrl->if_ctrl.stage;

    primask = __get_PRIMASK();
    __disable_irq();
    if (ctrl->fault == 0u)
    {
        ctrl->pwm_enabled = 1u;
        motor_ctrl_pwm_enable();
        ctrl->state = new_state;
    }
    __set_PRIMASK(primask);
}

static uint8_t motor_ctrl_is_reverse_requested(const motor_ctrl_t *ctrl)
{
    return ((ctrl->target_speed_rpm != 0) && ((ctrl->target_speed_rpm > 0) != (ctrl->if_ctrl.direction > 0.0f))) ? 1u : 0u;
}

/* ========================= 对外接口 | Public API ========================= */

void motor_ctrl_init(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    const float current_bw_rad_s = FOC_TWO_PI * CURRENT_LOOP_BANDWIDTH_HZ;
    const float max_duty = motor_ctrl_pwm_get_max_duty();

    memset((void *)ctrl, 0, sizeof(motor_ctrl_t));
    ctrl->state = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    ctrl->state_prev = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    ctrl->stage_prev = (uint8_t)FOC_IF_STAGE_ALIGN;
    ctrl->task_divider_period = (uint16_t)PWM_PERIODS_PER_MS;

    /* 线性调制区上限 | Linear voltage limit ratio: |u|max / vbus = (2*max_duty - 1) / sqrt(3) */
    if ((max_duty > 0.5f) && (max_duty <= 1.0f))
    {
        ctrl->max_voltage_ratio = (2.0f * max_duty - 1.0f) * FOC_SQRT3_INV;
    }
    else
    {
        ctrl->max_voltage_ratio = FOC_SQRT3_INV;
    }

    /* 电流环零极点对消整定 | Pole-zero cancellation current PI: Kp = L*wc, Ki = R*wc */
    foc_pi_set_gains(&ctrl->current_pi_d, (float)MOTOR_INDUCTANCE_D_H * current_bw_rad_s,
                     (float)MOTOR_RESISTANCE_OHM * current_bw_rad_s, CONTROL_PWM_PERIOD_S);
    foc_pi_set_gains(&ctrl->current_pi_q, (float)MOTOR_INDUCTANCE_Q_H * current_bw_rad_s,
                     (float)MOTOR_RESISTANCE_OHM * current_bw_rad_s, CONTROL_PWM_PERIOD_S);
    foc_pi_set_gains(&ctrl->speed_pi, SPEED_LOOP_KP_A_PER_RPM, SPEED_LOOP_KI_A_PER_RPM_S, CONTROL_TASK_PERIOD_S);

    foc_smo_init(&ctrl->observer);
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

    /* 低于切换转速按停机处理 | Targets below IF_SWITCH_SPEED_RPM map to stop */
    if ((target_rpm != 0) && (foc_abs((float)target_rpm) < (float)IF_SWITCH_SPEED_RPM))
    {
        target_rpm = 0;
    }
    ctrl->target_speed_rpm = target_rpm;

    if ((ctrl->state == (uint8_t)MOTOR_CTRL_STATE_IDLE) && (target_rpm != 0))
    {
        motor_ctrl_start(ctrl, 0u);
    }
}

int32_t motor_ctrl_get_target(void) { return g_motor_ctrl.target_speed_rpm; }
void motor_ctrl_stop(void) { g_motor_ctrl.target_speed_rpm = 0; }

uint8_t motor_ctrl_clear_fault(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    uint32_t primask = __get_PRIMASK();
    uint8_t had_fault;

    __disable_irq();
    had_fault = (ctrl->fault != 0u) ? 1u : 0u;
    if (ctrl->pwm_enabled != 0u)
    {
        motor_ctrl_pwm_disable();
        ctrl->pwm_enabled = 0u;
    }
    ctrl->fault = 0u;
    ctrl->target_speed_rpm = 0;
    ctrl->state = (uint8_t)MOTOR_CTRL_STATE_IDLE;
    __set_PRIMASK(primask);
    return had_fault;
}

uint8_t motor_ctrl_get_state(void) { return g_motor_ctrl.state; }
uint8_t motor_ctrl_get_fault(void) { return g_motor_ctrl.fault; }
uint8_t motor_ctrl_is_running(void) { return (g_motor_ctrl.pwm_enabled != 0u) ? 1u : 0u; }
int32_t motor_ctrl_get_speed_rpm(void) { return (int32_t)g_motor_ctrl.speed_rpm; }
float motor_ctrl_get_vbus(void) { return g_motor_ctrl.vbus; }
float motor_ctrl_get_id(void) { return g_motor_ctrl.id; }
float motor_ctrl_get_iq(void) { return g_motor_ctrl.iq; }
uint8_t motor_ctrl_get_tick(void) { return g_motor_ctrl.tick; }

void motor_ctrl_set_feedback(float ia, float ib, float ic, float vbus)
{
    g_motor_ctrl.ia = ia;
    g_motor_ctrl.ib = ib;
    g_motor_ctrl.ic = ic;
    g_motor_ctrl.vbus = vbus;
}

/* ========================= 快环 (20kHz ISR) | Fast Loop ========================= */

void motor_ctrl_isr(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    foc_alpha_beta_t i_alpha_beta;
    foc_alpha_beta_t u_alpha_beta;
    foc_alpha_beta_t u_alpha_beta_applied;
    foc_dq_t i_dq;
    foc_dq_t u_dq;
    foc_svpwm_t svpwm;
    float sin_theta;
    float cos_theta;
    float sin_sample_theta;
    float cos_sample_theta;
    float theta;
    float max_voltage;
    float max_uq;
    uint8_t is_run;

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

    /* 2) 桥臂关断输出 50% 零矢量, 桥臂使能执行 FOC 控制 | Bridge off -> 50% duty, else run FOC */
    if (ctrl->pwm_enabled == 0u)
    {
        ctrl->overcurrent_count = 0u;
        ctrl->id = 0.0f;
        ctrl->iq = 0.0f;
        ctrl->ualpha_output = 0.0f;
        ctrl->ubeta_output = 0.0f;
        ctrl->ualpha_applied = 0.0f;
        ctrl->ubeta_applied = 0.0f;
        svpwm.duty[0] = 0.5f;
        svpwm.duty[1] = 0.5f;
        svpwm.duty[2] = 0.5f;
        motor_ctrl_pwm_generate(svpwm.duty);
    }
    else
    {
        /* 3) Clarke + 观测器 (输入为上拍实际作用电压) | Clarke + SMO (using last applied voltage) */
        foc_clarke_transform(ctrl->ia, ctrl->ib, ctrl->ic, &i_alpha_beta);
        motor_ctrl_calculate_applied_voltage(ctrl, ctrl->ualpha_applied, ctrl->ubeta_applied,
                                             &u_alpha_beta_applied.alpha, &u_alpha_beta_applied.beta);
        foc_smo_update(&ctrl->observer, u_alpha_beta_applied.alpha, u_alpha_beta_applied.beta,
                       i_alpha_beta.alpha, i_alpha_beta.beta);

        /* 4) 处理状态/阶段切换 (含投影切换) | Process state/stage transitions */
        motor_ctrl_process_state_switch(ctrl);
        is_run = (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_RUN) ? 1u : 0u;

        /* 5) 角度与电流给定选择 | Select control angle & current references */
        if (is_run != 0u)
        {
            theta = ctrl->observer.theta;
        }
        else
        {
            foc_if_update(&ctrl->if_ctrl);
            theta = ctrl->if_ctrl.theta;
            ctrl->id_ref = ctrl->if_ctrl.id_ref;
            ctrl->iq_ref = ctrl->if_ctrl.iq_ref;
        }

        /* 6) Park 变换 (闭环电流用采样时刻角 theta_s = theta - we*1.5*Ts) | Park transform */
        foc_sincos(theta, &sin_theta, &cos_theta);
        if (is_run != 0u)
        {
            foc_sincos(theta - ctrl->observer.omega_e * MOTOR_CTRL_VOLTAGE_DELAY_PWM_PERIODS * CONTROL_PWM_PERIOD_S,
                       &sin_sample_theta, &cos_sample_theta);
        }
        else
        {
            sin_sample_theta = sin_theta;
            cos_sample_theta = cos_theta;
        }
        foc_park_transform(&i_alpha_beta, sin_sample_theta, cos_sample_theta, &i_dq);
        ctrl->id = i_dq.d;
        ctrl->iq = i_dq.q;

        /* 7) 电流环 PI + 圆形电压限幅 (d 轴优先) | Current PI + circular voltage limit (d-axis priority):
         *    |ud| <= u_max,  |uq| <= sqrt(u_max^2 - ud^2),  u_max = vbus * max_voltage_ratio */
        max_voltage = ctrl->vbus * ctrl->max_voltage_ratio;
        u_dq.d = foc_pi_run(&ctrl->current_pi_d, ctrl->id_ref - i_dq.d, max_voltage, -max_voltage);
        max_uq = sqrtf((max_voltage - u_dq.d) * (max_voltage + u_dq.d));
        u_dq.q = foc_pi_run(&ctrl->current_pi_q, ctrl->iq_ref - i_dq.q, max_uq, -max_uq);

        /* 8) 反 Park + 电压流水 + SVPWM 发波 | Inv-Park + voltage pipeline + SVPWM */
        foc_inverse_park_transform(&u_dq, sin_theta, cos_theta, &u_alpha_beta);
        ctrl->ualpha_applied = ctrl->ualpha_output;
        ctrl->ubeta_applied = ctrl->ubeta_output;
        ctrl->ualpha_output = u_alpha_beta.alpha;
        ctrl->ubeta_output = u_alpha_beta.beta;
        foc_svpwm_calculate_duty(u_alpha_beta.alpha, u_alpha_beta.beta, ctrl->vbus, &svpwm);
        motor_ctrl_pwm_generate(svpwm.duty);
    }

    /* 9) 1ms 节拍与观测转速刷新 | 1ms tick & speed_rpm = we * 60 / (2*pi*P) */
    if (++ctrl->task_divider_count >= ctrl->task_divider_period)
    {
        ctrl->task_divider_count = 0u;
        ctrl->speed_rpm = ctrl->observer.omega_e * MOTOR_CTRL_ELEC_SPEED_TO_RPM;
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

void motor_ctrl_task(void)
{
    motor_ctrl_t *ctrl = &g_motor_ctrl;
    float feedback_rpm;

    if (ctrl->tick == ctrl->last_tick)
    {
        return;
    }
    ctrl->last_tick = ctrl->tick;

    motor_ctrl_protect_task_1ms(ctrl);
    if (ctrl->state == (uint8_t)MOTOR_CTRL_STATE_FAULT)
    {
        return;
    }

    feedback_rpm = ctrl->speed_rpm;

    switch (ctrl->state)
    {
    case (uint8_t)MOTOR_CTRL_STATE_IDLE:
        break;

    case (uint8_t)MOTOR_CTRL_STATE_ALIGN:
    case (uint8_t)MOTOR_CTRL_STATE_RAMP:
        if (ctrl->target_speed_rpm == 0)
        {
            motor_ctrl_return_to_idle(ctrl);
            break;
        }
        if (motor_ctrl_is_reverse_requested(ctrl) != 0u)
        {
            motor_ctrl_return_to_idle(ctrl);
            motor_ctrl_start(ctrl, 0u);
            break;
        }

        foc_if_task_1ms(&ctrl->if_ctrl, feedback_rpm, foc_smo_get_emf_amplitude(&ctrl->observer));
        if (ctrl->if_ctrl.fault != FOC_IF_FAULT_NONE)
        {
            motor_ctrl_trip(ctrl, (ctrl->if_ctrl.fault == FOC_IF_FAULT_LOST_SYNC) ? MOTOR_CTRL_FAULT_STALL : MOTOR_CTRL_FAULT_START_FAILED);
        }
        else if (ctrl->if_ctrl.stage == FOC_IF_STAGE_RAMP)
        {
            motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_RAMP);
        }
        break;

    case (uint8_t)MOTOR_CTRL_STATE_RUN:
        /* 投影后 d 轴电流给定按斜坡递减到 CURRENT_LOOP_D_REF_A | Ramp projected Id down to target */
        if (ctrl->id_ref != CURRENT_LOOP_D_REF_A)
        {
            ctrl->id_ref = motor_ctrl_ramp_step(ctrl->id_ref, CURRENT_LOOP_D_REF_A,
                                                ctrl->if_ctrl.id_ramp_a_per_s, ctrl->if_ctrl.id_ramp_a_per_s);
        }

        /* 停机或换向: 闭环减速到切换转速并稳住后再转开环拖停 | Stop/reverse -> decel to switch speed first */
        if ((ctrl->target_speed_rpm == 0) || (motor_ctrl_is_reverse_requested(ctrl) != 0u))
        {
            const float switch_speed = ctrl->if_ctrl.direction * (float)IF_SWITCH_SPEED_RPM;

            ctrl->speed_ref_rpm = motor_ctrl_ramp_step(ctrl->speed_ref_rpm, switch_speed,
                                                       SPEED_ACCELERATION_RPM_PER_S, SPEED_DECELERATION_RPM_PER_S);
            ctrl->iq_ref = foc_pi_run(&ctrl->speed_pi, ctrl->speed_ref_rpm - feedback_rpm,
                                      SPEED_LOOP_OUTPUT_LIMIT_A, -SPEED_LOOP_OUTPUT_LIMIT_A);
            if ((ctrl->speed_ref_rpm == switch_speed) && (++ctrl->settle_ms >= MOTOR_CTRL_DECELERATION_SETTLE_MS))
            {
                ctrl->settle_ms = 0u;
                motor_ctrl_set_state(ctrl, (uint8_t)MOTOR_CTRL_STATE_DECELERATION);
            }
            break;
        }
        ctrl->settle_ms = 0u;

        /* 速度斜坡 + 速度环 PI | Speed ramp + PI: iq_ref = PI(speed_ref - speed_rpm) */
        ctrl->speed_ref_rpm = motor_ctrl_ramp_step(ctrl->speed_ref_rpm, (float)ctrl->target_speed_rpm,
                                                   SPEED_ACCELERATION_RPM_PER_S, SPEED_DECELERATION_RPM_PER_S);
        ctrl->iq_ref = foc_pi_run(&ctrl->speed_pi, ctrl->speed_ref_rpm - feedback_rpm,
                                  SPEED_LOOP_OUTPUT_LIMIT_A, -SPEED_LOOP_OUTPUT_LIMIT_A);

        /* 闭环失步检测 | Closed-loop lost-sync: |speed_ref| > n_sw && |n| < 0.5*|speed_ref| */
        if ((foc_abs(ctrl->speed_ref_rpm) > (float)IF_SWITCH_SPEED_RPM) &&
            (foc_abs(feedback_rpm) < MOTOR_CTRL_LOST_SYNC_SPEED_RATIO * foc_abs(ctrl->speed_ref_rpm)))
        {
            if (++ctrl->lost_sync_ms >= MOTOR_CTRL_LOST_SYNC_CONFIRM_MS)
            {
                motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_LOST_SYNC);
            }
        }
        else
        {
            ctrl->lost_sync_ms = 0u;
        }
        break;

    case (uint8_t)MOTOR_CTRL_STATE_DECELERATION:
        foc_if_task_1ms(&ctrl->if_ctrl, feedback_rpm, 0.0f);
        if (foc_if_is_stopped(&ctrl->if_ctrl))
        {
            motor_ctrl_return_to_idle(ctrl);
            if (ctrl->target_speed_rpm != 0)
            {
                motor_ctrl_start(ctrl, 1u);
            }
        }
        break;

    default:
        motor_ctrl_trip(ctrl, MOTOR_CTRL_FAULT_LOST_SYNC);
        break;
    }
}
