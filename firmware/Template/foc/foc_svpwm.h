/**
 * \file foc_svpwm.h
 * \brief 零序注入法 SVPWM 调制 | Zero-sequence injection SVPWM modulation
 * \layer 控制算法层 (foc/) | Control Layer (foc/)
 */
#ifndef FOC_SVPWM_H
#define FOC_SVPWM_H

#include <stdint.h>

typedef struct
{
    float duty[3];  /* A / B / C 三相占空比 [0..1] | 3-phase duty cycles [0..1] */
    uint8_t sector; /* 所在扇区 1~6 (调试观测用) | Voltage sector 1..6 (debug only) */
} foc_svpwm_t;

/* 电压矢量 (ualpha, ubeta) [V] + 母线电压 vbus [V] -> 三相占空比 | Compute 3-phase duties from ualpha/ubeta */
void foc_svpwm_calculate_duty(float ualpha, float ubeta, float vbus, foc_svpwm_t *out);

#endif /* FOC_SVPWM_H */
