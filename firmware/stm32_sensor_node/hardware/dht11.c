/**
 * @file dht11.c
 * @brief DHT11 driver. Every wait has a timeout, so a missing sensor never blocks the loop.
 */
#include "dht11.h"
#include "delay.h"

static uint8_t dht_error;

static void pin_output(void)
{
    GPIO_InitTypeDef g;
    g.GPIO_Pin = DHT11_PIN;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &g);
}

static void pin_input(void)
{
    GPIO_InitTypeDef g;
    g.GPIO_Pin = DHT11_PIN;
    g.GPIO_Mode = GPIO_Mode_IN_FLOATING;   /* External pull-up */
    g.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &g);
}

/* Wait until the line reaches 'level'; returns 0 and sets dht_error on timeout */
static uint8_t wait_level(uint8_t level, uint32_t timeout_us)
{
    while (GPIO_ReadInputDataBit(DHT11_PORT, DHT11_PIN) != level) {
        if (timeout_us-- == 0U) {
            dht_error = 1U;
            return 0U;
        }
        delay_us(1U);
    }
    return 1U;
}

static void dht11_start(void)
{
    pin_output();
    GPIO_ResetBits(DHT11_PORT, DHT11_PIN);
    delay_ms(18U);                          /* Start signal >= 18 ms */
    GPIO_SetBits(DHT11_PORT, DHT11_PIN);
    delay_us(20U);
    pin_input();
}

/* Sensor answers 80 us low + 80 us high */
static uint8_t dht11_check_response(void)
{
    if (!wait_level(0U, 100U)) {
        return 0U;
    }
    if (!wait_level(1U, 100U)) {
        return 0U;
    }
    return wait_level(0U, 100U);
}

/* Bit: 50 us low, then 26-28 us high = 0, 70 us high = 1 */
static uint8_t dht11_read_byte(void)
{
    uint8_t data = 0U;

    for (uint8_t i = 0U; i < 8U; i++) {
        if (!wait_level(1U, 100U)) {
            return 0U;
        }
        delay_us(40U);
        if (GPIO_ReadInputDataBit(DHT11_PORT, DHT11_PIN)) {
            data |= (uint8_t)(1U << (7U - i));
        }
        if (!wait_level(0U, 100U)) {
            return 0U;
        }
    }
    return data;
}

uint8_t DHT11_Read_Data(float *temperature, float *humidity)
{
    uint8_t rh_int, rh_dec, t_int, t_dec, sum;

    dht_error = 0U;
    dht11_start();
    if (!dht11_check_response()) {
        return 1U;
    }

    rh_int = dht11_read_byte();
    rh_dec = dht11_read_byte();
    t_int = dht11_read_byte();
    t_dec = dht11_read_byte();
    sum = dht11_read_byte();

    if (dht_error || sum != (uint8_t)(rh_int + rh_dec + t_int + t_dec)) {
        return 1U;
    }
    /* Plausibility: DHT11 range is 20-90 %RH, 0-50 deg C */
    if (rh_int > 100U || t_int > 80U) {
        return 1U;
    }

    *humidity = (float)rh_int + (float)rh_dec / 10.0f;
    *temperature = (float)t_int + (float)(t_dec & 0x7FU) / 10.0f;
    if (t_dec & 0x80U) {
        *temperature = -*temperature;       /* Sign bit used by DHT11 clones */
    }
    return 0U;
}
