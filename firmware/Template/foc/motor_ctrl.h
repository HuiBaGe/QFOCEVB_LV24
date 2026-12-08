/**
 * \file motor_ctrl.h
 * \brief 无感 FOC 电机控制器: 状态机 / 双闭环调度 / 投影切换 / 保护
 *        Sensorless FOC motor controller: state machine, dual-loop scheduler, projection switch & protections
 * \layer 控制算法层 (foc/) 顶层 | Top of Control Layer (foc/)
 *
 * 状态流 | State Flow:
 *   IDLE -> ALIGN -> RAMP --(双 DQ 投影 | Dual-DQ projection)--> RUN -> DECELERATION -> IDLE
 *   任意故障 | Any fault -> FAULT (清障回 IDLE | clear -> IDLE)
 */
#ifndef MOTOR_CTRL_H
#define MOTOR_CTRL_H

#include <stdint.h>
#include "foc_smo.h"
#include "foc_if.h"
#include "foc_pi.h"

/* 主状态枚举 (3 号原为 BLEND 已预留空出) | Main controller states (3 reserved) */
typedef enum
{
    MOTOR_CTRL_STATE_IDLE = 0,         /* 停机 | Idle (PWM off) */
    MOTOR_CTRL_STATE_ALIGN = 1,        /* 转子定位 | Rotor alignment */
    MOTOR_CTRL_STATE_RAMP = 2,         /* 开环强拖 | Open-loop ramp */
    MOTOR_CTRL_STATE_RUN = 4,          /* 闭环运行 | Closed-loop run */
    MOTOR_CTRL_STATE_DECELERATION = 5, /* 开环减速停机 | Open-loop decel stop */
    MOTOR_CTRL_STATE_FAULT = 6         /* 故障锁存 | Fault latched */
} motor_ctrl_state_t;

/* 故障位图 | Fault bitmask */
#define MOTOR_CTRL_FAULT_OVERCURRENT (1u << 0)     /* 过流 | Overcurrent */
#define MOTOR_CTRL_FAULT_OVERVOLTAGE (1u << 1)     /* 母线过压 | Bus overvoltage */
#define MOTOR_CTRL_FAULT_UNDERVOLTAGE (1u << 2)    /* 母线欠压 | Bus undervoltage */
#define MOTOR_CTRL_FAULT_STALL (1u << 3)           /* 开环失步/堵转 | Open-loop stall */
#define MOTOR_CTRL_FAULT_START_FAILED (1u << 4)    /* 起动失败 (未收敛) | Startup failed */
#define MOTOR_CTRL_FAULT_LOST_SYNC (1u << 5)       /* 闭环失步 | Closed-loop lost sync */
#define MOTOR_CTRL_FAULT_OVERTEMPERATURE (1u << 6) /* 过温 | Overtemperature */

typedef struct
{
    /* ---- 状态与节拍 | State & timing ---- */
    volatile uint8_t state;       /* 当前状态 (慢环写, 快环读) | Current state */
    volatile uint8_t fault;       /* 故障位图 (非 0 锁存) | Latched fault mask */
    volatile uint8_t pwm_enabled; /* 1 = 桥臂已使能; 0 = 关断 | Bridge enable flag */
    volatile uint8_t tick;        /* 1ms 节拍号 (快环递增) | 1ms tick counter */
    uint8_t state_prev;           /* 快环上次状态号 | Previous state in ISR */
    uint8_t stage_prev;           /* 快环上次 IF 阶段号 | Previous IF stage in ISR */
    uint8_t last_tick;            /* 慢环上次处理节拍号 | Last tick handled in task */
    uint16_t task_divider_count;  /* 1ms 分频计数 | 1ms divider counter */
    uint16_t task_divider_period; /* 1ms 对应 PWM 拍数 | PWM ticks per 1ms */

    /* ---- 转速给定 | Speed command ---- */
    int32_t target_speed_rpm; /* 用户目标转速 [rpm] | Target mechanical speed [rpm] */
    float speed_ref_rpm;      /* 斜坡后转速给定 [rpm] | Ramped speed reference [rpm] */

    /* ---- 实时反馈与电压流水 | Feedback & voltage pipeline ---- */
    float ia;                /* A 相电流 [A] | Phase A current [A] */
    float ib;                /* B 相电流 [A] | Phase B current [A] */
    float ic;                /* C 相电流 [A] | Phase C current [A] */
    float vbus;              /* 母线电压 [V] | DC bus voltage [V] */
    float id;                /* 实测 d 轴电流 [A] | Measured d-axis current [A] */
    float iq;                /* 实测 q 轴电流 [A] | Measured q-axis current [A] */
    float ualpha_output;     /* 本拍输出电压 alpha (下拍生效) [V] | Next-cycle u_alpha */
    float ubeta_output;      /* 本拍输出电压 beta (下拍生效) [V] | Next-cycle u_beta */
    float ualpha_applied;    /* 上拍实际作用电压 alpha (供 SMO) [V] | Applied u_alpha for SMO */
    float ubeta_applied;     /* 上拍实际作用电压 beta (供 SMO) [V] | Applied u_beta for SMO */
    float max_voltage_ratio; /* 线性区限幅比: |u|max = vbus * ratio | Linear voltage limit ratio */

    /* ---- 控制子模块 | Control submodules ---- */
    foc_smo_t observer;    /* 滑模观测器 + PLL | SMO + PLL observer */
    foc_if_t if_ctrl;      /* IF 强拖起动模块 | IF startup controller */
    foc_pi_t current_pi_d; /* d 轴电流环 PI | d-axis current PI */
    foc_pi_t current_pi_q; /* q 轴电流环 PI | q-axis current PI */
    foc_pi_t speed_pi;     /* 速度环 PI | Speed PI */

    /* ---- 电流给定 | Current references ---- */
    volatile float iq_ref; /* q 轴电流给定 [A] | q-axis current ref [A] */
    volatile float id_ref; /* d 轴电流给定 [A] | d-axis current ref [A] */

    /* ---- 保护去抖计数 | Protection debounce counters ---- */
    uint8_t overcurrent_count;  /* 过流计数 [拍] | Overcurrent counter [ticks] */
    uint8_t overvoltage_count;  /* 过压计数 [ms] | Overvoltage counter [ms] */
    uint8_t undervoltage_count; /* 欠压计数 [ms] | Undervoltage counter [ms] */
    uint16_t lost_sync_ms;      /* 闭环失步计数 [ms] | Lost-sync counter [ms] */
    uint16_t settle_ms;         /* 停机切换前稳速计时 [ms] | Pre-decel settle timer [ms] */
    uint16_t protect_grace_ms;  /* 上电保护宽限计时 [ms] | Power-up grace timer [ms] */

    /* ---- 诊断量 | Diagnostics ---- */
    volatile float speed_rpm; /* 观测机械转速 [rpm] (每 1ms 刷新) | Estimated speed [rpm] */
} motor_ctrl_t;

extern motor_ctrl_t g_motor_ctrl;

/* 初始化与故障注入 | Init & fault trip */
void motor_ctrl_init(void);
void motor_ctrl_trip_fault(uint8_t fault);

/* 快环 (20kHz 中断) 与慢环 (1ms 主循环) | Fast loop (ISR) & slow loop (1ms task) */
void motor_ctrl_set_feedback(float ia, float ib, float ic, float vbus);
void motor_ctrl_isr(void);
void motor_ctrl_task(void);

/* 控制指令接口 (主循环) | Command API (main loop) */
void motor_ctrl_set_target(int32_t target_rpm);
int32_t motor_ctrl_get_target(void);
void motor_ctrl_stop(void);
uint8_t motor_ctrl_clear_fault(void);

/* 状态查询接口 | Status getters */
uint8_t motor_ctrl_get_state(void);
uint8_t motor_ctrl_get_fault(void);
uint8_t motor_ctrl_is_running(void);
int32_t motor_ctrl_get_speed_rpm(void);
float motor_ctrl_get_vbus(void);
float motor_ctrl_get_id(void);
float motor_ctrl_get_iq(void);
uint8_t motor_ctrl_get_tick(void);

#endif /* MOTOR_CTRL_H */
