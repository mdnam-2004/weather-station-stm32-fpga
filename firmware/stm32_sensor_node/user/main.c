/**
 * @file main.c
 * @brief STM32F103C8 environmental sensor node.
 *
 * Every 2 s: read the DHT11, MQ135 and GP2Y1010, evaluate sensor health and
 * send one CRC-protected frame to the FPGA bridge. An independent watchdog
 * resets the node if the loop stalls.
 */
#include "main.h"
#include "delay.h"
#include "dht11.h"
#include "sensor.h"
#include "uart_fpga.h"

static void gpio_init(void)
{
    GPIO_InitTypeDef g;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB, ENABLE);

    g.GPIO_Pin = DHT11_PIN;
    g.GPIO_Mode = GPIO_Mode_Out_PP;
    g.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(DHT11_PORT, &g);
    GPIO_SetBits(DHT11_PORT, DHT11_PIN);              /* Bus idle high */

    g.GPIO_Pin = GP2Y_LED_PIN;
    GPIO_Init(GP2Y_LED_PORT, &g);
    GP2Y_LED_OFF();

    g.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_3;             /* MQ135, GP2Y1010 Vo */
    g.GPIO_Mode = GPIO_Mode_AIN;
    GPIO_Init(GPIOA, &g);
}

static void iwdg_init(void)
{
    IWDG->KR = 0x5555U;        /* Unlock PR/RLR */
    IWDG->PR = 4U;             /* LSI / 64 */
    IWDG->RLR = IWDG_RELOAD;
    IWDG->KR = 0xAAAAU;        /* Reload */
    IWDG->KR = 0xCCCCU;        /* Start */
}

static void iwdg_feed(void)
{
    IWDG->KR = 0xAAAAU;
}

int main(void)
{
    sensor_frame_t frame = {0};
    uint8_t dht_fail_cnt = DHT11_LOST_COUNT;          /* No valid reading yet */
    uint32_t uptime_s = 0U;

    DWT_Init();
    gpio_init();
    Sensor_ADC_Init();
    FPGA_UART_Init();
    iwdg_init();

    delay_ms(1000);                                   /* DHT11 power-up settling */
    iwdg_feed();

    while (1) {
        float t = 0.0f, h = 0.0f;
        sensor_reading_t mq, dust;

        frame.status = 0U;

        /* DHT11: keep the previous value on failure and flag it */
        if (DHT11_Read_Data(&t, &h) == 0U) {
            frame.temp_c = t;
            frame.hum_pct = h;
            dht_fail_cnt = 0U;
        } else {
            frame.status |= STATUS_DHT_STALE;
            if (dht_fail_cnt < 0xFFU) {
                dht_fail_cnt++;
            }
        }
        if (dht_fail_cnt >= DHT11_LOST_COUNT) {
            frame.status |= STATUS_DHT_LOST;
        }

        mq = Sensor_Read_MQ135();
        frame.mq135_raw = mq.raw;
        if (mq.fault) {
            frame.status |= STATUS_MQ_FAULT;
        }
        if (uptime_s < MQ135_WARMUP_S) {
            frame.status |= STATUS_MQ_WARMUP;
        }

        dust = Sensor_Read_Dust();
        frame.dust_ugm3 = dust.value;
        if (dust.fault) {
            frame.status |= STATUS_DUST_FAULT;
        }

        FPGA_Send_Frame(&frame);
        iwdg_feed();

        delay_ms(SAMPLE_PERIOD_MS);
        iwdg_feed();
        uptime_s += SAMPLE_PERIOD_MS / 1000U;
    }
}
