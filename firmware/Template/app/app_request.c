/**
 * \file app_request.c
 * \brief 应用请求信箱实现: 主循环把 g_app_request.op 翻译成电机控制接口调用
 *        Application request mailbox: the main loop turns g_app_request.op into API calls
 * \layer 应用层 (app/) | Application Layer (app/)
 *
 * 编码器校准只由请求起动 (没有上电自动校准); 结果留在 RAM 里 (g_motor_ctrl.enc_calib), 并立即用于编码器跟踪
 * | Nothing is started at power-up; the result stays in RAM and is applied to the encoder tracking
 */
#include "app_request.h"
#include "app_setup.h"
#include "motor_ctrl.h"
#include "speed_pot.h"

volatile app_request_t g_app_request = {0u, 0.0f, 0};

void app_request_init(void)
{
    g_app_request.op = 0u;
    g_app_request.arg0 = 0.0f;
    g_app_request.result = 0;
}

#if (APP_SPEED_POT_ENABLE != 0)
/* 运动请求接管电位计 | A motion request takes over from the pot */
static void app_request_take_over(void)
{
    speed_pot_set_override();
}
#else
static void app_request_take_over(void)
{
}
#endif

void app_request_task(void)
{
    const uint32_t op = g_app_request.op;
    int32_t result = (int32_t)APP_REQUEST_RESULT_BAD;

    if (op == 0u)
    {
        return;
    }

    switch (op)
    {
    case APP_REQUEST_CLEAR_FAULT:
        result = (int32_t)motor_ctrl_clear_fault();
        break;

    case APP_REQUEST_ENC_CALIB:
        result = (int32_t)motor_ctrl_encoder_calibrate_start(); /* 1 = 已起动 | started */
        break;

    case APP_REQUEST_SET_SPEED:
        app_request_take_over();
        motor_ctrl_set_target((int32_t)g_app_request.arg0);
        result = motor_ctrl_get_target();
        break;

    case APP_REQUEST_SET_POSITION:
        app_request_take_over();
        result = (int32_t)motor_ctrl_set_position(g_app_request.arg0); /* 0 = 起动被拒绝 (未校准...) | refused */
        break;

    case APP_REQUEST_SET_POSITION_ZERO:
        motor_ctrl_set_position_zero();
        result = 0;
        break;

    case APP_REQUEST_GET_STATUS:
        result = (int32_t)(((uint32_t)motor_ctrl_get_fault() << 8) | motor_ctrl_get_state());
        break;

    case APP_REQUEST_GET_POSITION:
        g_app_request.arg0 = motor_ctrl_get_position();
        result = 0;
        break;

    default:
        break;
    }

    g_app_request.result = result;
    g_app_request.op = 0u; /* 最后清请求号, 表示已处理完 | Handled */
}
