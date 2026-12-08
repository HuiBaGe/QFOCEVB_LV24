/**
 * \file adcMeas.h
 * \brief ADC 采样快照与物理量标定系数 | ADC measurement snapshot & physical scaling factors
 * \layer 板级层 (src/board/) | Board Layer (src/board/)
 *
 * 换算公式 | Scaling formulas (computed in adc_meas_init):
 *   G               = Rf / Rin
 *   current_a_per_lsb = (Vref / FS) / G / R_shunt * cal_ratio   [A/LSB]
 *   vbus_v_per_lsb    = (Vref / FS) * (R1 + R2) / R2            [V/LSB]
 *   voltage_v_per_lsb = Vref / FS                               [V/LSB]
 */
#ifndef ADC_MEAS_H
#define ADC_MEAS_H

#include <stdint.h>

typedef struct
{
    /* ---- 上电零偏 [LSB] | Power-up zero-current offsets [LSB] ---- */
    int16_t current_channel0_offset_adc; /* 电流通道 0 零偏 (A 相) | Ch0 offset (Ia) */
    int16_t current_channel1_offset_adc; /* 电流通道 1 零偏 (B 相) | Ch1 offset (Ib) */
    int16_t phase_voltage_a_offset_adc;  /* A 相电压零偏 | Phase A voltage offset */
    int16_t phase_voltage_b_offset_adc;  /* B 相电压零偏 | Phase B voltage offset */
    int16_t phase_voltage_c_offset_adc;  /* C 相电压零偏 | Phase C voltage offset */

    /* ---- 采样原始值 [LSB] | Raw ADC snapshots [LSB] ---- */
    int16_t current_channel0_adc; /* 通道 0 相电流 (A 相) | Ch0 phase current (Ia) */
    int16_t current_channel1_adc; /* 通道 1 相电流 (B 相) | Ch1 phase current (Ib) */
    int16_t vbus_adc;             /* 母线电压 | DC bus voltage */
    int16_t ntc_adc_filtered;     /* NTC 滤波后原始值 | Filtered NTC ADC */
    int16_t speed_pot_adc;        /* 调速电位计 | Speed potentiometer */
    int16_t mcu_temperature_adc;  /* MCU 内部温度传感器 | MCU internal temp sensor */

    /* ---- 慢变量 (100ms 更新) | Slow engineering values (100ms) ---- */
    int16_t inverter_temperature_decic; /* 逆变器温度 [0.1 C] | Inverter temp [0.1 C] */
    int16_t mcu_temperature_c;          /* MCU 温度 [C] | MCU temp [C] */

    /* ---- 标定系数 | Scaling factors ---- */
    float current_a_per_lsb; /* 相电流系数 [A/LSB] | Phase current scale [A/LSB] */
    float vbus_v_per_lsb;    /* 母线电压系数 [V/LSB] | Bus voltage scale [V/LSB] */
    float voltage_v_per_lsb; /* 通用电压系数 [V/LSB] | Direct ADC voltage scale [V/LSB] */
} adc_meas_t;

extern volatile adc_meas_t g_adc_meas;

void adc_meas_init(void); /* 计算 ADC 标定系数 | Compute ADC scaling factors */

#endif /* ADC_MEAS_H */
