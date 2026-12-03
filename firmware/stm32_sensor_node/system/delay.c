/**
 * @file delay.c
 * @brief Busy-wait delays based on the DWT cycle counter.
 */
#include "delay.h"

void DWT_Init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000UL);
    while ((DWT->CYCCNT - start) < ticks) {
    }
}

void delay_ms(uint32_t ms)
{
    while (ms--) {
        delay_us(1000U);
    }
}
