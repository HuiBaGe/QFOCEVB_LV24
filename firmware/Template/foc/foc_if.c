/**
 * \file foc_if.c
 * \brief IF 强拖与开环减速停机实现 | IF open-loop startup & deceleration implementation
 * \layer 控制算法层 (foc/), 仅被 motor_ctrl.c 调用 | Control Layer (foc/), called by motor_ctrl.c
 */
#include "foc_if.h"
#include "foc_math.h"
#include "foc_config.h"

/* 机械转速 [rpm] <-> 电角频率 [Hz]: f = n * P / 60 */
#define FOC_IF_OPENLOOP_START_FREQ_HZ ((float)IF_OPENLOOP_START_SPEED_RPM * (float)MOTOR_POLE_PAIRS / 60.0f)
#define FOC_IF_OPENLOOP_MAX_FREQ_HZ ((float)IF_OPENLOOP_MAX_SPEED_RPM * (float)MOTOR_POLE_PAIRS / 60.0f)

/* n_ol = dir * f_ol * 60 / P */
static float foc_if_freq_to_rpm(const foc_if_t *if_ctrl, float freq_hz)
{
    return if_ctrl->direction * freq_hz * (60.0f / (float)MOTOR_POLE_PAIRS);
}

/* f_ol = |n| * P / 60 */
static float foc_if_rpm_to_freq(float speed_rpm)
{
    return foc_abs(speed_rpm) * ((float)MOTOR_POLE_PAIRS / 60.0f);
}

void foc_if_start(foc_if_t *if_ctrl, float direction)
{
    if_ctrl->stage = FOC_IF_STAGE_ALIGN;
    if_ctrl->fault = FOC_IF_FAULT_NONE;
    if_ctrl->direction = (direction < 0.0f) ? -1.0f : 1.0f;
    if_ctrl->align_hold_ms = 0u;
    if_ctrl->theta_openloop = 0.0f;
    if_ctrl->openloop_freq_hz = 0.0f;
    if_ctrl->openloop_speed_rpm = 0.0f;
    if_ctrl->start_current_a = IF_START_CURRENT_A;
    if_ctrl->converged_ms = 0u;
    if_ctrl->lost_sync_ms = 0u;
    if_ctrl->switch_wait_ms = 0u;
    if_ctrl->switch_id_a = 0.0f;
    if_ctrl->id_ramp_a_per_s = 0.0f;
    if_ctrl->stop_hold_ms = 0u;
    if_ctrl->theta = 0.0f;
    if_ctrl->id_ref = IF_ALIGN_CURRENT_A;
    if_ctrl->iq_ref = 0.0f;
}

void foc_if_enter_ramp(foc_if_t *if_ctrl)
{
    /* 令电流矢量 (0, dir*I_start) 落在定位角 0 处无突跳 | Align initial current vector with 0 rad:
     *   theta_ol = wrap_2pi(-dir * pi/2) */
    if_ctrl->openloop_freq_hz = FOC_IF_OPENLOOP_START_FREQ_HZ;
    if_ctrl->theta_openloop = (if_ctrl->direction > 0.0f) ? (FOC_TWO_PI - FOC_HALF_PI) : FOC_HALF_PI;
}

void foc_if_restart(foc_if_t *if_ctrl, float direction, float held_theta)
{
    foc_if_start(if_ctrl, direction);
    if_ctrl->stage = FOC_IF_STAGE_RAMP;
    if_ctrl->openloop_freq_hz = FOC_IF_OPENLOOP_START_FREQ_HZ;
    /* theta_ol = wrap_2pi(held_theta - dir * pi/2) */
    if_ctrl->theta_openloop = foc_wrap_2pi(held_theta - if_ctrl->direction * FOC_HALF_PI);
}

void foc_if_start_deceleration(foc_if_t *if_ctrl, float theta_observer, float speed_rpm)
{
    float freq_hz = foc_if_rpm_to_freq(speed_rpm);

    if (freq_hz > FOC_IF_OPENLOOP_MAX_FREQ_HZ)
    {
        freq_hz = FOC_IF_OPENLOOP_MAX_FREQ_HZ;
    }
    if_ctrl->stage = FOC_IF_STAGE_DECELERATION;
    if_ctrl->fault = FOC_IF_FAULT_NONE;
    if_ctrl->openloop_freq_hz = freq_hz;
    /* 电流矢量对准当前观测 d 轴, 避免转矩阶跃 | Align current vector with rotor d-axis:
     *   theta_ol = wrap_2pi(theta_smo - dir * pi/2) */
    if_ctrl->theta_openloop = foc_wrap_2pi(theta_observer - if_ctrl->direction * FOC_HALF_PI);
    if_ctrl->stop_hold_ms = 0U;
}

uint8_t foc_if_is_stopped(const foc_if_t *if_ctrl)
{
    return ((if_ctrl->stage == FOC_IF_STAGE_DECELERATION) && (if_ctrl->stop_hold_ms >= IF_DECELERATION_HOLD_MS)) ? 1u : 0u;
}

void foc_if_task_1ms(foc_if_t *if_ctrl, float observed_speed_rpm, float observed_emf_v)
{
    float openloop_rpm;

    if_ctrl->openloop_speed_rpm = foc_if_freq_to_rpm(if_ctrl, if_ctrl->openloop_freq_hz);

    switch (if_ctrl->stage)
    {
    case FOC_IF_STAGE_ALIGN:
        if (++if_ctrl->align_hold_ms >= IF_ALIGN_HOLD_MS)
        {
            if_ctrl->stage = FOC_IF_STAGE_RAMP;
            if_ctrl->converged_ms = 0u;
            if_ctrl->lost_sync_ms = 0u;
            if_ctrl->switch_wait_ms = 0u;
        }
        break;

    case FOC_IF_STAGE_RAMP:
    {
        /* 期望反电动势幅值 | Expected back-EMF: E_ol = psi_f * 2*pi * f_ol */
        float emf_expected = SMO_EMF_COEFFICIENT_V_PER_RAD_S * FOC_TWO_PI * if_ctrl->openloop_freq_hz;
        uint8_t emf_valid = (observed_emf_v >= (float)IF_CONVERGE_EMF_RATIO * emf_expected) ? 1u : 0U;

        openloop_rpm = if_ctrl->openloop_speed_rpm;

        /* 收敛判据 | Convergence criteria (hold IF_CONVERGE_HOLD_MS):
         *   |n_smo - n_ol| < IF_CONVERGE_SPEED_ERROR_RPM  &&  E_smo >= IF_CONVERGE_EMF_RATIO * E_ol */
        if ((foc_abs(observed_speed_rpm - openloop_rpm) < (float)IF_CONVERGE_SPEED_ERROR_RPM) && (emf_valid != 0u))
        {
            if (if_ctrl->converged_ms < IF_CONVERGE_HOLD_MS)
            {
                if_ctrl->converged_ms++;
            }
        }
        else
        {
            if_ctrl->converged_ms = 0u;
        }

        /* 失步检测 | Lost-sync detection (above blank speed, hold IF_LOST_SYNC_CONFIRM_MS):
         *   dir * n_smo < (1 - IF_LOST_SYNC_SPEED_RATIO) * |n_ol| */
        if ((foc_abs(openloop_rpm) > (float)IF_LOST_SYNC_BLANK_RPM) &&
            (if_ctrl->direction * observed_speed_rpm < (1.0f - IF_LOST_SYNC_SPEED_RATIO) * foc_abs(openloop_rpm)))
        {
            if (++if_ctrl->lost_sync_ms >= IF_LOST_SYNC_CONFIRM_MS)
            {
                if_ctrl->fault = FOC_IF_FAULT_LOST_SYNC;
            }
        }
        else
        {
            if_ctrl->lost_sync_ms = 0u;
        }

        if (if_ctrl->fault == FOC_IF_FAULT_NONE)
        {
            if ((if_ctrl->direction * openloop_rpm >= (float)IF_SWITCH_SPEED_RPM) && (if_ctrl->converged_ms >= IF_CONVERGE_HOLD_MS))
            {
                /* 仅置切换请求, 投影由快环同一拍完成 | Request fast-loop projection switch */
                if_ctrl->stage = FOC_IF_STAGE_SWITCH;
            }
            else
            {
                if (if_ctrl->direction * openloop_rpm >= (float)IF_SWITCH_SPEED_RPM)
                {
                    if_ctrl->switch_wait_ms++;
                }
                if (if_ctrl->switch_wait_ms >= IF_SWITCH_TIMEOUT_MS)
                {
                    if_ctrl->fault = (emf_valid != 0u) ? FOC_IF_FAULT_NOT_CONVERGED : FOC_IF_FAULT_LOST_SYNC;
                }
                else if (if_ctrl->openloop_freq_hz >= FOC_IF_OPENLOOP_MAX_FREQ_HZ)
                {
                    if_ctrl->fault = FOC_IF_FAULT_NOT_CONVERGED;
                }
            }
        }
        break;
    }

    case FOC_IF_STAGE_SWITCH:
    case FOC_IF_STAGE_DONE:
        break;

    case FOC_IF_STAGE_DECELERATION:
        if ((if_ctrl->openloop_freq_hz <= 0.0f) && (if_ctrl->stop_hold_ms < IF_DECELERATION_HOLD_MS))
        {
            if_ctrl->stop_hold_ms++;
        }
        break;

    default:
        break;
    }
}

void foc_if_update(foc_if_t *if_ctrl)
{
    switch (if_ctrl->stage)
    {
    case FOC_IF_STAGE_ALIGN:
        if_ctrl->theta = 0.0f;
        if_ctrl->id_ref = IF_ALIGN_CURRENT_A;
        if_ctrl->iq_ref = 0.0f;
        break;

    case FOC_IF_STAGE_RAMP:
        /* f_ol += a_ol * Ts,  theta_ol = wrap_2pi(theta_ol + dir * 2*pi * f_ol * Ts) */
        if_ctrl->openloop_freq_hz += IF_OPENLOOP_ACCELERATION_HZ_PER_S * CONTROL_PWM_PERIOD_S;
        if (if_ctrl->openloop_freq_hz > FOC_IF_OPENLOOP_MAX_FREQ_HZ)
        {
            if_ctrl->openloop_freq_hz = FOC_IF_OPENLOOP_MAX_FREQ_HZ;
        }
        if_ctrl->theta_openloop = foc_wrap_2pi(if_ctrl->theta_openloop + if_ctrl->direction * FOC_TWO_PI * if_ctrl->openloop_freq_hz * CONTROL_PWM_PERIOD_S);
        if_ctrl->theta = if_ctrl->theta_openloop;
        if_ctrl->id_ref = 0.0f;
        if_ctrl->iq_ref = if_ctrl->direction * if_ctrl->start_current_a;
        break;

    case FOC_IF_STAGE_SWITCH:
    case FOC_IF_STAGE_DONE:
        break;

    case FOC_IF_STAGE_DECELERATION:
        /* f_ol -= a_ol * Ts,  theta_ol = wrap_2pi(theta_ol + dir * 2*pi * f_ol * Ts) */
        if_ctrl->openloop_freq_hz -= IF_OPENLOOP_ACCELERATION_HZ_PER_S * CONTROL_PWM_PERIOD_S;
        if (if_ctrl->openloop_freq_hz < 0.0f)
        {
            if_ctrl->openloop_freq_hz = 0.0f;
        }
        if_ctrl->theta_openloop = foc_wrap_2pi(if_ctrl->theta_openloop + if_ctrl->direction * FOC_TWO_PI * if_ctrl->openloop_freq_hz * CONTROL_PWM_PERIOD_S);
        if_ctrl->theta = if_ctrl->theta_openloop;
        if_ctrl->id_ref = 0.0f;
        if_ctrl->iq_ref = if_ctrl->direction * if_ctrl->start_current_a;
        break;

    default:
        if_ctrl->stage = FOC_IF_STAGE_ALIGN;
        break;
    }
}
