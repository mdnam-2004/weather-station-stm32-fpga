/**
 * @file dht11.h
 * @brief DHT11 temperature / humidity sensor, single-wire protocol with timeouts.
 */
#ifndef DHT11_H
#define DHT11_H

#include "main.h"

/**
 * Read temperature (deg C) and relative humidity (%).
 * @return 0 on success, 1 on timeout or checksum error (outputs untouched)
 */
uint8_t DHT11_Read_Data(float *temperature, float *humidity);

#endif /* DHT11_H */
