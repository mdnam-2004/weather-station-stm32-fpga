/**
 * @file uart_fpga.h
 * @brief USART2 TX link to the FPGA bridge.
 *
 * Frame (13 bytes, multi-byte fields big-endian):
 *   [AA][55][LEN=9][T_H][T_L][H_H][H_L][MQ_H][MQ_L][PM_H][PM_L][STATUS][CRC8]
 *   T      int16, temperature x 10 (deg C)
 *   H      uint16, relative humidity x 10 (%)
 *   MQ     uint16, MQ135 averaged ADC value
 *   PM     uint16, dust density x 100 (ug/m3)
 *   STATUS sensor health flags (STATUS_*)
 *   CRC8   poly 0x07, init 0x00, over LEN..STATUS
 */
#ifndef UART_FPGA_H
#define UART_FPGA_H

#include "main.h"

#define STATUS_DHT_STALE   0x01U  /* DHT11 read failed, previous value repeated */
#define STATUS_DHT_LOST    0x02U  /* DHT11 failed DHT11_LOST_COUNT times in a row */
#define STATUS_MQ_FAULT    0x04U  /* MQ135 input at a rail (open / short) */
#define STATUS_MQ_WARMUP   0x08U  /* MQ135 heater still warming up */
#define STATUS_DUST_FAULT  0x10U  /* GP2Y1010 output at a rail */

#define FRAME_PAYLOAD_LEN  9U

typedef struct {
    float temp_c;
    float hum_pct;
    uint16_t mq135_raw;
    float dust_ugm3;
    uint8_t status;
} sensor_frame_t;

void FPGA_UART_Init(void);
void FPGA_Send_Frame(const sensor_frame_t *f);
uint8_t FPGA_Crc8(const uint8_t *data, uint32_t len);

#endif /* UART_FPGA_H */
