/**
 * @file sensor.c
 * @brief ADC1 analog sensors: MQ135 (PA0) and GP2Y1010 dust sensor (PA3, LED on PA1).
 */
#include "sensor.h"
#include "delay.h"

#define ADC_TIMEOUT_LOOP 10000U

static uint8_t at_rail(uint16_t raw)
{
    return (uint8_t)(raw < ADC_RAIL_LOW || raw > ADC_RAIL_HIGH);
}

void Sensor_ADC_Init(void)
{
    ADC_InitTypeDef a;

    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
    RCC_ADCCLKConfig(RCC_PCLK2_Div6);                   /* 72 / 6 = 12 MHz (max 14 MHz) */

    a.ADC_Mode = ADC_Mode_Independent;
    a.ADC_ScanConvMode = DISABLE;
    a.ADC_ContinuousConvMode = DISABLE;
    a.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    a.ADC_DataAlign = ADC_DataAlign_Right;
    a.ADC_NbrOfChannel = 1;
    ADC_Init(ADC1, &a);
    ADC_Cmd(ADC1, ENABLE);

    ADC_ResetCalibration(ADC1);
    while (ADC_GetResetCalibrationStatus(ADC1)) {
    }
    ADC_StartCalibration(ADC1);
    while (ADC_GetCalibrationStatus(ADC1)) {
    }
}

uint16_t Sensor_Read_ADC(uint8_t channel)
{
    ADC_RegularChannelConfig(ADC1, channel, 1, ADC_SampleTime_55Cycles5);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    for (uint32_t i = 0U; i < ADC_TIMEOUT_LOOP; i++) {
        if (ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) != RESET) {
            return ADC_GetConversionValue(ADC1);
        }
    }
    return 0xFFFFU;                                     /* Timeout: reported as a fault */
}

sensor_reading_t Sensor_Read_MQ135(void)
{
    sensor_reading_t r = {0};
    uint32_t sum = 0U;
    uint8_t fault = 0U;

    for (uint32_t i = 0U; i < MQ135_SAMPLES; i++) {
        uint16_t v = Sensor_Read_ADC(MQ135_ADC_CH);
        fault |= at_rail(v);
        sum += (v > 4095U) ? 4095U : v;
        delay_us(100U);
    }
    r.raw = (uint16_t)(sum / MQ135_SAMPLES);
    r.value = (float)r.raw;
    r.fault = (uint8_t)(fault && at_rail(r.raw));       /* Persistent rail only */
    return r;
}

/*
 * GP2Y1010 timing (datasheet): LED pulse 0.32 ms every 10 ms, sample Vo 0.28 ms
 * after the LED turns on. Density = (0.17 * Vo - 0.1) mg/m3.
 */
sensor_reading_t Sensor_Read_Dust(void)
{
    sensor_reading_t r = {0};
    uint32_t sum = 0U;

    for (uint32_t i = 0U; i < GP2Y_SAMPLES; i++) {
        GP2Y_LED_ON();
        delay_us(280U);
        uint16_t v = Sensor_Read_ADC(GP2Y_ADC_CH);
        delay_us(40U);
        GP2Y_LED_OFF();
        delay_us(9680U);
        sum += (v > 4095U) ? 4095U : v;
    }
    r.raw = (uint16_t)(sum / GP2Y_SAMPLES);

    /* A healthy sensor outputs about 0.6 V in clean air; 0 V means no supply or open wire */
    r.fault = at_rail(r.raw);

    float vo = (float)r.raw * 3.3f / 4095.0f / ADC_DIVIDER_RATIO;
    float dust = (0.17f * vo - 0.1f) * 1000.0f;
    r.value = (dust < 0.0f) ? 0.0f : dust;
    return r;
}
