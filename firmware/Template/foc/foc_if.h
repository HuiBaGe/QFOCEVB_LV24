/**
 * \file foc_if.h
 * \brief IF 强拖起动与开环减速停机 | IF open-loop startup & deceleration stop
 * \layer 控制算法层 (foc/), 仅被 motor_ctrl.c 调用 | Control Layer (foc/), called by motor_ctrl.c
 *
 * 阶段 | Stages: ALIGN (定位) -> RAMP (开环加速) -> SWITCH (请求投影切换) -> DONE (已闭环) / DECELERATION (开环减速)
 * 开环律 | Open-loop law:
 *   f_ol += a_ol * Ts,  theta_ol += dir * 2*pi * f_ol * Ts,  (id_ref, iq_ref) = (0, dir * I_start)
 *   电流矢量角 = theta_ol + dir*90 deg ~= 转子 d 轴 | Current vector at theta_ol + dir*90 deg ~= rotor d-axis
 */
#ifndef FOC_IF_H
#define FOC_IF_H

#include <stdint.h>

/* IF 阶段 | IF startup stages */
typedef enum
{
    FOC_IF_STAGE_ALIGN = 0,    /* 定位 | Rotor alignment */
    FOC_IF_STAGE_RAMP,         /* 开环强拖加速 | Open-loop speed ramp */
    FOC_IF_STAGE_SWITCH,       /* 切换请求 (待快环投影) | Switch request (fast-loop projection) */
    FOC_IF_STAGE_DONE,         /* 已切入闭环 | Closed-loop active */
    FOC_IF_STAGE_DECELERATION  /* 开环减速停机 | Open-loop deceleration stop */
} foc_if_stage_t;

/* 起动故障码 | Startup fault codes */
#define FOC_IF_FAULT_NONE (0u)
#define FOC_IF_FAULT_NOT_CONVERGED (1u) /* 观测器未收敛 | Observer not converged */
#define FOC_IF_FAULT_LOST_SYNC (2u)     /* 失步 / 堵转 | Lost sync / stall */

typedef struct
{
    foc_if_stage_t stage; /* 当前阶段 | Current stage */
    uint8_t fault;        /* 起动故障 (FOC_IF_FAULT_xxx) | Startup fault */
    float direction;      /* 方向 (+1 正转 / -1 反转) | Direction (+1 / -1) */

    /* ---- 定位 | Alignment ---- */
    uint32_t align_hold_ms; /* 定位保持计时 [ms] | Align hold timer [ms] */

    /* ---- 开环强拖 | Open-loop ramp ---- */
    float theta_openloop;     /* 开环电角度 theta_ol [rad] | Open-loop electrical angle [rad] */
    float openloop_freq_hz;   /* 开环电角频率 f_ol [Hz] (>= 0) | Open-loop electrical freq [Hz] */
    float start_current_a;    /* 启动电流幅值 I_start [A] | Startup current magnitude [A] */
    float openloop_speed_rpm; /* 开环机械转速 n_ol = dir*f_ol*60/P [rpm] | Open-loop mech speed [rpm] */

    /* ---- 收敛与失步计时 | Convergence & lost-sync timers ---- */
    uint32_t converged_ms;   /* 连续收敛计时 [ms] | Continuous convergence timer [ms] */
    uint32_t lost_sync_ms;   /* 连续失步计时 [ms] | Continuous lost-sync timer [ms] */
    uint32_t switch_wait_ms; /* 到达切换转速后的等待计时 [ms] | Wait timer after switch speed [ms] */

    /* ---- 投影切换记录 (由快环写入) | Projection switch state (written in fast loop) ---- */
    float switch_id_a;     /* 切换瞬间投影得到的 d 轴电流 [A] | Projected d-axis current at switch [A] */
    float id_ramp_a_per_s; /* 切闭环后 id_ref 递减斜率 [A/s] | Post-switch id_ref ramp rate [A/s] */

    /* ---- 减速停机 | Deceleration stop ---- */
    uint32_t stop_hold_ms; /* 频率降为 0 后的保持计时 [ms] | Zero-speed hold timer [ms] */

    /* ---- 本拍输出 | Current-tick outputs ---- */
    float theta;  /* 输出电角度 [rad] | Output electrical angle [rad] */
    float id_ref; /* 输出 d 轴电流给定 [A] | Output d-axis current ref [A] */
    float iq_ref; /* 输出 q 轴电流给定 [A] | Output q-axis current ref [A] */
} foc_if_t;

void foc_if_start(foc_if_t *if_ctrl, float direction);                                  /* 冷起动进入 ALIGN | Cold start -> ALIGN */
void foc_if_enter_ramp(foc_if_t *if_ctrl);                                              /* 快环初始化 RAMP 起点 | Fast-loop RAMP init */
void foc_if_restart(foc_if_t *if_ctrl, float direction, float held_theta);              /* 已知转子角直接进 RAMP | Warm restart -> RAMP */
void foc_if_task_1ms(foc_if_t *if_ctrl, float observed_speed_rpm, float observed_emf_v); /* 1ms 慢环阶段推进 | 1ms stage/convergence task */
void foc_if_update(foc_if_t *if_ctrl);                                                  /* 快环角度与电流给定更新 | Fast-loop angle/ref update */
void foc_if_start_deceleration(foc_if_t *if_ctrl, float theta_observer, float speed_rpm); /* 快环切入开环减速 | Enter open-loop decel */
uint8_t foc_if_is_stopped(const foc_if_t *if_ctrl);                                     /* 1 = 减速停稳 | 1 = deceleration complete */

#endif /* FOC_IF_H */
