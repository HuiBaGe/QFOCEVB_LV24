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

#endif /* APP_SETUP_H */
