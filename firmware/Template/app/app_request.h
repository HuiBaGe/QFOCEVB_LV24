/**
 * \file app_request.h
 * \brief 应用请求信箱: 不改固件, 由调试器 (J-Link 内存窗口 / 上位机) 或应用代码向电机控制接口下发命令
 *        Application request mailbox: drive the motor control API from a debugger memory window,
 *        a host tool, or application code, without changing the firmware
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 用法 | Usage (three 32-bit words, write arg0 first, then op):
 *   1. g_app_request.arg0 = 参数 (没有参数的命令不用写)       | the argument (if any)
 *   2. g_app_request.op   = APP_REQUEST_xxx                   | write the request number
 *   3. 等 g_app_request.op 回 0 (主循环几微秒内处理完), 读 g_app_request.result
 *      | wait for op to return to 0, then read result (interface return value, -1 = bad request)
 *
 * 结果数据 | Results are not returned here: they stay in RAM where the API puts them
 *   校准: g_motor_ctrl.enc_calib | calibration: g_motor_ctrl.enc_calib
 *
 * 电位计 | Pot: a motion request takes over from the potentiometer until the pot returns to zero
 *   (APP_SPEED_POT_ENABLE = 1 时) | when the potentiometer is enabled
 */
#ifndef APP_REQUEST_H
#define APP_REQUEST_H

#include <stdint.h>

/* 请求号 | Request numbers */
#define APP_REQUEST_CLEAR_FAULT 1u    /* 清锁存故障 (同 speed pot 回零) | Clear latched faults */
#define APP_REQUEST_ENC_CALIB 3u      /* 起动编码器校准 (转子会转一整圈) | Start encoder calibration */
#define APP_REQUEST_SET_SPEED 4u      /* arg0 = 转速 [rpm], 0 = 停机 | Speed command */
#define APP_REQUEST_SET_POSITION 5u   /* arg0 = 目标位置 [rev] (多圈机械位置), 进入位置模式 | Position command */
#define APP_REQUEST_SET_POSITION_ZERO 6u /* 当前位置记为 0 | Define the current position as zero */
#define APP_REQUEST_GET_STATUS 8u     /* result = 状态机状态 (高 8 位: 故障位图) | Read state & fault */
#define APP_REQUEST_GET_POSITION 9u   /* arg0 = 实测位置 [rev] | Read the measured position */

#define APP_REQUEST_RESULT_BAD (-1) /* 请求号无效 | Unknown request number */

typedef struct
{
    volatile uint32_t op;    /* 请求号 (主循环处理后清 0) | Request number (cleared when handled) */
    volatile float arg0;     /* 参数 / 返回的浮点结果 | Argument / float result */
    volatile int32_t result; /* 接口返回值 | Result of the call */
} app_request_t;

extern volatile app_request_t g_app_request;

void app_request_init(void); /* 清信箱 | Clear the mailbox */
void app_request_task(void); /* 主循环每圈调用 | Call in the main loop */

#endif /* APP_REQUEST_H */
