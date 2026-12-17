/**
 * \file motor_ctrl.h
 * \brief 有感 FOC 电机控制器: 状态机 / 电流环快环 / 速度环与位置环慢环 / 编码器校准集成 / 保护
 *        Sensor-based FOC motor controller: state machine, fast current loop, slow speed & position
 *        loops, encoder calibration integration, protections
 * \layer 控制算法层 (foc/) 顶层 | Top of Control Layer (foc/)
 *
 * 状态流 | State Flow:
 *   IDLE -> RUN (用编码器电角度直接闭环, 不用定位和强拖 | closed loop from standstill, no align / drag)
 *   RUN  -> IDLE (转速给定斜坡到 0 后关 PWM | speed ramps to zero, then PWM off)
 *   IDLE -> ENC_CALIB -> IDLE (小电流拖动转子校准零位 / 方向 / 极对数 | encoder calibration)
 *   任意故障 | Any fault -> FAULT (清障回 IDLE | clear -> IDLE)
 *
 * 环路 | Loops:
 *   快环 20kHz : 编码器跟踪 -> Park -> 电流环 PI -> 反 Park -> SVPWM
 *   慢环 1ms   : 位置环 P (位置模式) -> 转速斜坡 -> 速度环 PI -> iq_ref
 * 位置单位是机械圈 [rev], 多圈, 零点由 foc_enc_reset_position() 定义 | Position in multi-turn revolutions
 */
#ifndef MOTOR_CTRL_H
#define MOTOR_CTRL_H

#include <stdint.h>
#include "foc_enc.h"
#include "foc_enc_calib.h"
#include "foc_pi.h"

/* 主状态枚举 | Main controller states (numbers kept from the sensorless controller) */
typedef enum
{
    MOTOR_CTRL_STATE_IDLE = 0,        /* 停机 | Idle (PWM off) */
    MOTOR_CTRL_STATE_RUN = 4,         /* 闭环运行 (速度 / 位置) | Closed-loop run */
    MOTOR_CTRL_STATE_FAULT = 6,       /* 故障锁存 | Fault latched */
    MOTOR_CTRL_STATE_ENC_CALIB = 7    /* 编码器校准 (小电流拖动) | Encoder calibration */
} motor_ctrl_state_t;

/* 控制模式 (RUN 态) | Control mode in RUN */
typedef enum
{
    MOTOR_CTRL_MODE_SPEED = 0,    /* 调速 | Speed control */
    MOTOR_CTRL_MODE_POSITION = 1  /* 定位 (速度环作内环) | Position control with the speed loop inside */
} motor_ctrl_mode_t;

/* 故障位图 | Fault bitmask */
#define MOTOR_CTRL_FAULT_OVERCURRENT (1u << 0)     /* 过流 / 硬件刹车 | Overcurrent / hardware break */
#define MOTOR_CTRL_FAULT_OVERVOLTAGE (1u << 1)     /* 母线过压 | Bus overvoltage */
#define MOTOR_CTRL_FAULT_UNDERVOLTAGE (1u << 2)    /* 母线欠压 | Bus undervoltage */
#define MOTOR_CTRL_FAULT_SENSOR (1u << 3)          /* 编码器无有效读数 | Encoder lost */
#define MOTOR_CTRL_FAULT_FOLLOWING (1u << 4)       /* 位置跟随误差过大 | Position following error */
#define MOTOR_CTRL_FAULT_OVERTEMPERATURE (1u << 6) /* 过温 | Overtemperature */

/* 起动被拒绝的原因 (start_refused, 诊断用) | Why the last start was refused */
#define MOTOR_CTRL_REFUSE_NONE (0u)
#define MOTOR_CTRL_REFUSE_NOT_CALIBRATED (1u) /* 编码器未校准 | Encoder not calibrated */
#define MOTOR_CTRL_REFUSE_SENSOR (2u)        /* 编码器没有效读数 / 未就绪 | No valid encoder reading */

typedef struct
{
    /* ---- 状态与节拍 | State & timing ---- */
    volatile uint8_t state;       /* 当前状态 (慢环写, 快环读) | Current state */
    volatile uint8_t fault;       /* 故障位图 (非 0 锁存) | Latched fault mask */
    volatile uint8_t pwm_enabled; /* 1 = 桥臂已使能; 0 = 关断 | Bridge enable flag */
    volatile uint8_t tick;        /* 1ms 节拍号 (快环递增) | 1ms tick counter */
    uint8_t state_prev;           /* 快环上次状态号 (切换时清积分器) | Previous state in ISR */
    uint8_t last_tick;            /* 慢环上次处理节拍号 | Last tick handled in task */
    uint16_t task_divider_count;  /* 1ms 分频计数 | 1ms divider counter */
    uint16_t task_divider_period; /* 1ms 对应 PWM 拍数 | PWM ticks per 1ms */
    volatile uint8_t start_refused; /* MOTOR_CTRL_REFUSE_xxx | Reason of the last refused start */

    /* ---- 给定 | Command ---- */
    volatile uint8_t control_mode;    /* motor_ctrl_mode_t | Speed or position mode */
    volatile int32_t target_speed_rpm; /* 转速目标 [rpm] (速度模式; 0 = 停机) | Target speed [rpm] */
    float speed_ref_rpm;              /* 斜坡后的转速给定 [rpm] | Ramped speed reference */
    volatile float position_target_rev; /* 位置目标 [rev] (位置模式) | Target position [rev] */
    float position_ref_rev;           /* 梯形轨迹发生器的位置给定 [rev] | Position reference from the profile */
    float position_vel_ref_rpm;       /* 轨迹发生器的速度 (速度前馈) [rpm] | Profile velocity (velocity FF) */
    volatile float speed_cmd_rpm;     /* 位置环输出的转速指令 (速度斜坡前) [rpm] | Speed command of the position loop */
    float speed_cmd_prev_rpm;         /* 上一拍的位置环转速指令 (算加速度前馈) | Previous speed command */

    /* ---- 实时反馈 | Feedback ---- */
    float ia;            /* A 相电流 [A] | Phase A current [A] */
    float ib;            /* B 相电流 [A] | Phase B current [A] */
    float ic;            /* C 相电流 [A] | Phase C current [A] */
    float vbus;          /* 母线电压 [V] | DC bus voltage [V] */
    float id;            /* 实测 d 轴电流 [A] | Measured d-axis current [A] */
    float iq;            /* 实测 q 轴电流 [A] | Measured q-axis current [A] */
    float max_voltage_ratio; /* 线性区限幅比: |u|max = vbus * ratio | Linear voltage limit ratio */
    uint16_t encoder_raw;    /* 本拍编码器帧 (由 motor_ctrl_set_feedback 传入) | This tick's encoder frame */
    uint8_t encoder_valid;
    uint8_t encoder_roll;

    /* ---- 控制子模块 | Control submodules ---- */
    foc_enc_t encoder;                 /* 编码器跟踪 (电角度 / 转速 / 位置) | Encoder tracking */
    foc_enc_calib_t enc_calib;         /* 编码器校准 | Encoder calibration */
    foc_pi_t current_pi_d;             /* d 轴电流环 PI | d-axis current PI */
    foc_pi_t current_pi_q;             /* q 轴电流环 PI | q-axis current PI */
    foc_pi_t speed_pi;                 /* 速度环 PI | Speed PI */

    /* ---- 本拍 d / q 轴电压 | Current-tick dq voltage ---- */
    float ud; /* 本拍 d 轴电压 [V] | d-axis voltage of this tick */
    float uq; /* 本拍 q 轴电压 [V] | q-axis voltage of this tick */

    /* ---- 电流给定 | Current references ---- */
    volatile float iq_ref; /* q 轴电流给定 [A] | q-axis current ref [A] */
    volatile float id_ref; /* d 轴电流给定 [A] | d-axis current ref [A] */

    /* ---- 保护去抖计数 | Protection debounce counters ---- */
    uint8_t overcurrent_count;  /* 过流计数 [拍] | Overcurrent counter [ticks] */
    uint8_t overvoltage_count;  /* 过压计数 [ms] | Overvoltage counter [ms] */
    uint8_t undervoltage_count; /* 欠压计数 [ms] | Undervoltage counter [ms] */
    uint16_t following_ms;      /* 位置跟随误差计数 [ms] | Following-error counter [ms] */
    uint16_t stop_ms;           /* 停转确认计时 [ms] | Standstill confirm timer [ms] */
    uint16_t protect_grace_ms;  /* 上电保护宽限计时 [ms] | Power-up grace timer [ms] */

    /* ---- 诊断量 | Diagnostics ---- */
    volatile float speed_rpm;       /* 机械转速 [rpm] (编码器 PLL) | Measured speed [rpm] */
    volatile float position_rev;    /* 多圈机械位置 [rev] | Measured position [rev] */
    volatile float theta_e_rad;     /* 本拍 Park 变换用的电角度 [rad] | Electrical angle used for Park */
    volatile float iq_ff_a;         /* 位置环加速度前馈 [A] | Acceleration feed-forward */

    /* ---- 256ms 平均值 (每 1ms 采一点, 诊断用: 匀速下 id_avg 应接近 0, 否则电角度有偏差)
     *    | 256 ms means (1 sample per ms): at constant speed id_avg ~ 0 when the angle is right */
    volatile float id_avg;          /* id 平均 [A] | Mean d-axis current */
    volatile float iq_avg;          /* iq 平均 [A] | Mean q-axis current */
    volatile float speed_avg_rpm;   /* 转速平均 [rpm] | Mean speed */
    float diag_id_acc;
    float diag_iq_acc;
    float diag_speed_acc;
    uint16_t diag_n;
} motor_ctrl_t;

extern motor_ctrl_t g_motor_ctrl;

/* 初始化与故障注入 | Init & fault trip */
void motor_ctrl_init(void);
void motor_ctrl_trip_fault(uint8_t fault);

/* 快环 (20kHz 中断): 电流与母线电压 + 本拍编码器帧 (raw / valid / Status.Roll_cnt)
 * | Fast loop: currents, bus voltage and this tick's encoder frame */
void motor_ctrl_set_feedback(float ia, float ib, float ic, float vbus, uint16_t encoder_raw,
                             uint8_t encoder_valid, uint8_t encoder_roll);
void motor_ctrl_isr(void);
void motor_ctrl_task(void); /* 慢环 (1ms 主循环) | Slow loop (1ms main loop) */

/* 速度控制接口 (主循环) | Speed command API (main loop); 未校准时起动被拒绝, target 清 0 */
void motor_ctrl_set_target(int32_t target_rpm);
int32_t motor_ctrl_get_target(void);
void motor_ctrl_stop(void); /* 两种模式下都是: 转速给定归零, 斜坡停机 | Ramp to zero and stop */
uint8_t motor_ctrl_clear_fault(void);

/* 位置控制接口 (主循环) | Position API (main loop): 目标为多圈机械位置 [rev] */
uint8_t motor_ctrl_set_position(float target_rev); /* 进入位置模式; 返回 0 = 起动被拒绝 | Enter position mode */
float motor_ctrl_get_position(void);               /* 实测位置 [rev] | Measured position */
void motor_ctrl_set_position_zero(void);           /* 当前位置记为 0 | Define the current position as zero */

/* 状态查询接口 | Status getters */
uint8_t motor_ctrl_get_state(void);
uint8_t motor_ctrl_get_fault(void);
uint8_t motor_ctrl_is_running(void);
uint8_t motor_ctrl_get_mode(void);
int32_t motor_ctrl_get_speed_rpm(void);
float motor_ctrl_get_vbus(void);
float motor_ctrl_get_id(void);
float motor_ctrl_get_iq(void);
uint8_t motor_ctrl_get_tick(void);

/* 编码器校准 (零位 / 方向 / 极对数, 小电流拖动转子) | Encoder calibration (drags the rotor)
 * 由应用调用 start(); 结果留在 g_motor_ctrl.enc_calib (RAM) 里, 并立即用于编码器跟踪
 * | started only by the application; results stay in RAM and are applied to the encoder tracking */
uint8_t motor_ctrl_encoder_calibrate_start(void);      /* 仅 IDLE、无故障、无转速指令、编码器有读数时允许 | Start (1 = ok) */
void motor_ctrl_encoder_calibrate_abort(void);         /* 中止 | Abort */
uint8_t motor_ctrl_encoder_calibrate_get_state(void);  /* foc_enc_calib_state_t | Calibration state */
uint8_t motor_ctrl_is_calibrated(void);                /* 1 = 当前电角度可信 (校准过或用编译期值) | Angle trustworthy */

#endif /* MOTOR_CTRL_H */
