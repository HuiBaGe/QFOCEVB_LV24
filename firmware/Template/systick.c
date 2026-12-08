/*!
    \file    systick.c
    \brief   systick config and handler

   \version 2024-12-20, V2.6.0, firmware for GD32F303
*/

#include "gd32f30x.h"
#include "systick.h"

static __IO uint32_t delay_ms_count = 0;

/*!
    \brief      configure systick
    \param[in]  none
    \param[out] none
    \retval     none
*/
void systick_config(void)
{
    /* set systick reload value to have 1ms interrupt, clock source is HCLK/8 */
    SysTick_Config(SystemCoreClock / 8000);
}

/*!
    \brief      delay a certain of time
    \param[in]  count: delay in ms
    \param[out] none
    \retval     none
*/
void delay_1ms(uint32_t count)
{
    delay_ms_count = count;
    while (0 != delay_ms_count)
    {
        --delay_ms_count;
        for (volatile uint32_t i = 0; i < 9100; i++);
    }
}

/*!
    \brief      decrement the delay_ms_count in systick interrupt
    \param[in]  none
    \param[out] none
    \retval     none
*/
void delay_decrement(void)
{
    if (0 != delay_ms_count)
    {
        delay_ms_count--;
    }
}
