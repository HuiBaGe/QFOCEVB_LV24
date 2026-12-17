/**
 * \file app_setup.h
 * \brief 应用层编译配置: 看门狗参数与整数一阶低通宏
 *        Application build configuration: watchdog timing & integer 1st-order LPF macro
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#ifndef APP_SETUP_H
#define APP_SETUP_H

/* 独立看门狗 (IRC32K = 32kHz) | Independent watchdog:
 *   t_timeout = APP_WATCHDOG_RELOAD * prescaler / 32000 = 250 * 64 / 32000 = 500 ms */
#define APP_WATCHDOG_PRESCALER (FWDGT_PSC_DIV64) /* 64 分频 | /64 prescaler */
#define APP_WATCHDOG_RELOAD (250u)               /* 重装值 (~500ms) | Reload (~500ms) */

/* 整数一阶低通 (带四舍五入, K = shift) | Rounded integer 1st-order LPF:
 *   y[n] = y[n-1] + ((x[n] - y[n-1]) + 2^(K-1)) >> K  <=>  y = (1 - 2^-K)*y + 2^-K*x
 *   时间常数 | Time constant: tau ~= (2^K - 1) * T_sample */
#define APP_LOWPASS_SHIFT_ROUND(output, input, shift)                                  \
    do                                                                                 \
    {                                                                                  \
        (output) = (output) + (((input) - (output) + (1 << ((shift) - 1))) >> (shift)); \
    } while (0)

/* 调速电位计: 1 = 电位计控制转速 (100ms 任务, 与 main 一致); 0 = 关闭电位计, 转速只由接口给
 * (motor_ctrl_set_target / 应用请求), 上电后不因电位计位置起动电机
 * | 1 = speed potentiometer enabled; 0 = pot off, speed only through the API */
#ifndef APP_SPEED_POT_ENABLE
#define APP_SPEED_POT_ENABLE (1u)
#endif

/* 串口 JustFloat 示波器流 (app.c 的 app_dev_scope_log_isr): 0 = 关闭, 串口留给应用自己的文本输出
 * (例如用 printf 打印调试信息; 这时 newlib 的 printf 需要 GCC_project/Makefile 里 syscalls.c 的 _write)
 * | JustFloat scope stream switch: 0 = off, the UART is free for the application's own text output */
#ifndef APP_SCOPE_LOG_ENABLE
#define APP_SCOPE_LOG_ENABLE (1u)
#endif

#endif /* APP_SETUP_H */
