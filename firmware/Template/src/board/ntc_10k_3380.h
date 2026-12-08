/**
 * \file ntc_10k_3380.h
 * \brief 10k B3380 NTC 查表线性插值换算 | 10k B3380 NTC LUT + linear interpolation
 * \layer 板级层 (src/board/) | Board Layer (src/board/)
 *
 * 分压拓扑 | Divider (10k pull-up to 3.3V, 12-bit ADC):
 *   adc = 4095 * R_ntc / (R_ntc + 10k)
 * 段内插值 | Segment interpolation (table[i] >= adc > table[i+1], step = 50 = 5.0 C):
 *   T [0.1 C] = T_min + i * 50 + (adc_high - adc) * 50 / (adc_high - adc_low)
 */
#ifndef NTC_10K_3380_H
#define NTC_10K_3380_H

#include <stdint.h>

#define NTC_10K_3380_TABLE_SIZE (34u)                       /* 表点数 (-40..+125 C, 5 C/step) | LUT size */
#define NTC_10K_3380_STEP_DECIC (50)                        /* 步进 [0.1 C] | Step [0.1 C] */
#define NTC_10K_3380_MIN_TEMPERATURE_DECIC (-400)           /* 下限 -40.0 C [0.1 C] | Min temp */
#define NTC_10K_3380_MAX_TEMPERATURE_DECIC (1250)           /* 上限 +125.0 C [0.1 C] | Max temp */
#define NTC_10K_3380_SHORT_CIRCUIT_TEMPERATURE_DECIC (1500) /* 短路 (adc=0) -> +150.0 C | Short fault */

/* 10k B25/85=3380K 实测 R-T 表对应的 12 位 ADC 码 (随温度单调递减) | Monotonic decreasing ADC LUT */
static const uint16_t ntc_10k_3380_adc_table[NTC_10K_3380_TABLE_SIZE] = {
    3896, /*  -40 C  R=195.652k */
    3836, /*  -35 C  R=148.171k */
    3763, /*  -30 C  R=113.347k */
    3675, /*  -25 C  R= 87.559k */
    3572, /*  -20 C  R= 68.237k */
    3452, /*  -15 C  R= 53.650k */
    3315, /*  -10 C  R= 42.506k */
    3162, /*   -5 C  R= 33.892k */
    2995, /*    0 C  R= 27.219k */
    2816, /*   +5 C  R= 22.021k */
    2629, /*  +10 C  R= 17.926k */
    2435, /*  +15 C  R= 14.674k */
    2240, /*  +20 C  R= 12.081k */
    2048, /*  +25 C  R= 10.000k */
    1859, /*  +30 C  R=  8.315k */
    1679, /*  +35 C  R=  6.948k */
    1509, /*  +40 C  R=  5.834k */
    1350, /*  +45 C  R=  4.917k */
    1203, /*  +50 C  R=  4.161k */
    1070, /*  +55 C  R=  3.535k */
     948, /*  +60 C  R=  3.014k */
     841, /*  +65 C  R=  2.586k */
     746, /*  +70 C  R=  2.228k */
     661, /*  +75 C  R=  1.925k */
     586, /*  +80 C  R=  1.669k */
     519, /*  +85 C  R=  1.452k */
     461, /*  +90 C  R=  1.268k */
     409, /*  +95 C  R=  1.110k */
     363, /* +100 C  R=  0.974k */
     324, /* +105 C  R=  0.858k */
     289, /* +110 C  R=  0.758k */
     258, /* +115 C  R=  0.672k */
     230, /* +120 C  R=  0.596k */
     206, /* +125 C  R=  0.531k */
};

/* ADC 码 -> 温度 [0.1 C] (全整数运算) | Convert 12-bit ADC code to 0.1 C */
static inline int16_t ntc_10k_3380_adc_to_temperature(uint16_t adc)
{
    int16_t index;

    if (adc == 0U)
    {
        return NTC_10K_3380_SHORT_CIRCUIT_TEMPERATURE_DECIC;
    }
    if (adc >= ntc_10k_3380_adc_table[0])
    {
        return NTC_10K_3380_MIN_TEMPERATURE_DECIC;
    }
    if (adc <= ntc_10k_3380_adc_table[NTC_10K_3380_TABLE_SIZE - 1u])
    {
        return NTC_10K_3380_MAX_TEMPERATURE_DECIC;
    }

    for (index = 0; index < (int16_t)(NTC_10K_3380_TABLE_SIZE - 1u); index++)
    {
        if (adc <= ntc_10k_3380_adc_table[index + 1])
        {
            continue;
        }
        break;
    }

    {
        const uint16_t adc_high = ntc_10k_3380_adc_table[index];
        const uint16_t adc_low = ntc_10k_3380_adc_table[index + 1];
        const int16_t fraction_decic = (int16_t)(((int32_t)(adc_high - adc) * NTC_10K_3380_STEP_DECIC) /
                                                 (int32_t)(adc_high - adc_low));
        return (int16_t)(NTC_10K_3380_MIN_TEMPERATURE_DECIC + index * NTC_10K_3380_STEP_DECIC + fraction_decic);
    }
}

#endif /* NTC_10K_3380_H */
