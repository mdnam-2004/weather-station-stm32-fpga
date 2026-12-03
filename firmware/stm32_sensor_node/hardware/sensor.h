/**
 * @file sensor.h
 * @brief ADC1 analog sensors: MQ135 gas sensor and GP2Y1010 optical dust sensor.
 */
#ifndef SENSOR_H
#define SENSOR_H

#include "main.h"

#if GP2Y_LED_ACTIVE_HIGH
#define GP2Y_LED_ON()   GPIO_SetBits(GP2Y_LED_PORT, GP2Y_LED_PIN)
#define GP2Y_LED_OFF()  GPIO_ResetBits(GP2Y_LED_PORT, GP2Y_LED_PIN)
#else
#define GP2Y_LED_ON()   GPIO_ResetBits(GP2Y_LED_PORT, GP2Y_LED_PIN)
#define GP2Y_LED_OFF()  GPIO_SetBits(GP2Y_LED_PORT, GP2Y_LED_PIN)
#endif

typedef struct {
    uint16_t raw;     /* Averaged 12-bit ADC value */
    float value;      /* Engineering value (dust: ug/m3) */
    uint8_t fault;    /* 1 if the input sits at a rail */
} sensor_reading_t;

void Sensor_ADC_Init(void);
uint16_t Sensor_Read_ADC(uint8_t channel);

/** MQ135 averaged raw value (uncalibrated air-quality index). */
sensor_reading_t Sensor_Read_MQ135(void);

/** GP2Y1010 dust density in ug/m3, averaged over GP2Y_SAMPLES LED pulses. */
sensor_reading_t Sensor_Read_Dust(void);

#endif /* SENSOR_H */
