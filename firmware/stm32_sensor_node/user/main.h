/**
 * @file main.h
 * @brief STM32F103C8 sensor node: pin map and calibration constants.
 *
 * Pin map (matches the carrier PCB):
 *   PA0  ADC1_IN0   MQ135 analog output (through a divider)
 *   PA1  GPIO       GP2Y1010 IR LED drive
 *   PA2  USART2_TX  to FPGA pin 25
 *   PA3  ADC1_IN3   GP2Y1010 Vo (through a divider)
 *   PA4  GPIO       DHT11 data (external 4.7-10 kOhm pull-up)
 */
#ifndef MAIN_H
#define MAIN_H

#include "stm32f10x.h"

/* DHT11 */
#define DHT11_PORT              GPIOA
#define DHT11_PIN               GPIO_Pin_4
#define DHT11_LOST_COUNT        3U      /* Consecutive failures before DHT_LOST */

/* MQ135 */
#define MQ135_ADC_CH            ADC_Channel_0
#define MQ135_SAMPLES           16U
#define MQ135_WARMUP_S          180U    /* Heater warm-up, readings flagged meanwhile */

/* GP2Y1010 dust sensor */
#define GP2Y_ADC_CH             ADC_Channel_3
#define GP2Y_LED_PORT           GPIOA
#define GP2Y_LED_PIN            GPIO_Pin_1
#define GP2Y_LED_ACTIVE_HIGH    1       /* 1: LED driven through a transistor, 0: direct */
#define GP2Y_SAMPLES            10U     /* One pulse per 10 ms */

/* Analog front end */
#define ADC_DIVIDER_RATIO       0.6f    /* R2 / (R1 + R2) before the ADC pins, 1.0 if none */
#define ADC_RAIL_LOW            20U     /* Below: open input / missing supply */
#define ADC_RAIL_HIGH           4075U   /* Above: saturated / shorted input */

/* Link to the FPGA */
#define FPGA_UART_BAUDRATE      115200U
#define SAMPLE_PERIOD_MS        2000U

/* Independent watchdog: LSI 40 kHz / 64 = 625 Hz, 2500 counts = 4 s */
#define IWDG_RELOAD             2500U

#endif /* MAIN_H */
