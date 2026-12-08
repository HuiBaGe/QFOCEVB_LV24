/*!
    \file    systick.h
    \brief   systick config and handler header

   \version 2024-12-20, V2.6.0, firmware for GD32F303
*/

#ifndef SYSTICK_H
#define SYSTICK_H

#include "stdint.h"

void systick_config(void);
void delay_1ms(uint32_t count);
void delay_decrement(void);

#endif /* SYSTICK_H */
