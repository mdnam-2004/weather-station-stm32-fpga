/**
 * @file uart_fpga.c
 * @brief USART2 TX (PA2) to the FPGA bridge, 115200 8N1.
 */
#include "uart_fpga.h"

void FPGA_UART_Init(void)
{
    GPIO_InitTypeDef g;
    USART_InitTypeDef u;

    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2, ENABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA, ENABLE);

    /* TX only: PA3 (USART2_RX) is used as an ADC input */
    g.GPIO_Pin = GPIO_Pin_2;
    g.GPIO_Mode = GPIO_Mode_AF_PP;
    g.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(GPIOA, &g);

    u.USART_BaudRate = FPGA_UART_BAUDRATE;
    u.USART_WordLength = USART_WordLength_8b;
    u.USART_StopBits = USART_StopBits_1;
    u.USART_Parity = USART_Parity_No;
    u.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    u.USART_Mode = USART_Mode_Tx;
    USART_Init(USART2, &u);
    USART_Cmd(USART2, ENABLE);
}

uint8_t FPGA_Crc8(const uint8_t *data, uint32_t len)
{
    uint8_t crc = 0x00U;
    for (uint32_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0U; b < 8U; b++) {
            crc = (crc & 0x80U) ? (uint8_t)((crc << 1) ^ 0x07U) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static void send_byte(uint8_t b)
{
    while (USART_GetFlagStatus(USART2, USART_FLAG_TXE) == RESET) {
    }
    USART_SendData(USART2, b);
}

static uint16_t clamp_u16(float v)
{
    if (v < 0.0f) {
        return 0U;
    }
    if (v > 65535.0f) {
        return 65535U;
    }
    return (uint16_t)(v + 0.5f);
}

void FPGA_Send_Frame(const sensor_frame_t *f)
{
    uint8_t frame[3U + FRAME_PAYLOAD_LEN + 1U];
    float t10 = f->temp_c * 10.0f;
    int16_t t = (int16_t)((t10 >= 0.0f) ? (t10 + 0.5f) : (t10 - 0.5f));
    uint16_t h = clamp_u16(f->hum_pct * 10.0f);
    uint16_t pm = clamp_u16(f->dust_ugm3 * 100.0f);    /* Saturates at 655.35 ug/m3 */

    frame[0] = 0xAAU;
    frame[1] = 0x55U;
    frame[2] = FRAME_PAYLOAD_LEN;
    frame[3] = (uint8_t)((uint16_t)t >> 8);
    frame[4] = (uint8_t)((uint16_t)t & 0xFFU);
    frame[5] = (uint8_t)(h >> 8);
    frame[6] = (uint8_t)(h & 0xFFU);
    frame[7] = (uint8_t)(f->mq135_raw >> 8);
    frame[8] = (uint8_t)(f->mq135_raw & 0xFFU);
    frame[9] = (uint8_t)(pm >> 8);
    frame[10] = (uint8_t)(pm & 0xFFU);
    frame[11] = f->status;
    frame[12] = FPGA_Crc8(&frame[2], 1U + FRAME_PAYLOAD_LEN);

    for (uint32_t i = 0U; i < sizeof(frame); i++) {
        send_byte(frame[i]);
    }
    while (USART_GetFlagStatus(USART2, USART_FLAG_TC) == RESET) {
    }
}
