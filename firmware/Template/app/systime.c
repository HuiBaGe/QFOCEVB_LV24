/**
 * \file systime.c
 * \brief 系统时基实现 | System timebase implementation
 * \layer 应用层 (app/) | Application Layer (app/)
 */
#include "systime.h"

volatile systime_t g_systime;

void systime_increment(void)
{
    g_systime.tick_count++;
}

uint32_t systime_get_u32(void)
{
    return g_systime.tick_count;
}

uint16_t systime_get_u16(void)
{
    return (uint16_t)g_systime.tick_count;
}
