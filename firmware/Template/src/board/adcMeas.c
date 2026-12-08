/**
 * \file adcMeas.c
 * \brief ADC 物理量标定系数初始化 | ADC physical scaling factor initialization
 * \layer 板级层 (src/board/) | Board Layer (src/board/)
 */
#include "adcMeas.h"
#include "ZF_EVB_L24V1.h"

volatile adc_meas_t g_adc_meas;

void adc_meas_init(void)
{
    /* 差分运放增益 | Op-amp gain: G = Rf / Rin */
    const float amplifier_gain = BOARD_CURRENT_AMPLIFIER_FEEDBACK_OHM / BOARD_CURRENT_AMPLIFIER_INPUT_OHM;

    /* 电流 | Current [A/LSB]: (Vref / FS) / G / R_shunt * cal_ratio */
    g_adc_meas.current_a_per_lsb = ((BOARD_ADC_VREF_V / BOARD_ADC_FULL_SCALE_ADC) / amplifier_gain /
                                    BOARD_CURRENT_SHUNT_OHM) *
                                   BOARD_CURRENT_SENSE_CALIBRATION_RATIO;

    /* 母线电压 | Bus voltage [V/LSB]: (Vref / FS) * (R1 + R2) / R2 */
    g_adc_meas.vbus_v_per_lsb = (BOARD_ADC_VREF_V / BOARD_ADC_FULL_SCALE_ADC) *
                                ((float)(BOARD_VBUS_DIVIDER_R1 + BOARD_VBUS_DIVIDER_R2) / (float)BOARD_VBUS_DIVIDER_R2);

    /* 通用直接采样电压 | Direct voltage [V/LSB]: Vref / FS */
    g_adc_meas.voltage_v_per_lsb = BOARD_ADC_VREF_V / BOARD_ADC_FULL_SCALE_ADC;
}
