/**
 * @file delay.h
 * @brief Busy-wait delays based on the DWT cycle counter (Cortex-M3).
 */
#ifndef DELAY_H
#define DELAY_H

#include "stm32f10x.h"

/** Enable the cycle counter; call once before any delay. */
void DWT_Init(void);
void delay_us(uint32_t us);
void delay_ms(uint32_t ms);

#endif /* DELAY_H */
