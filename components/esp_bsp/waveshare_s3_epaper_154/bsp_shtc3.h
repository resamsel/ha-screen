#pragma once
#include <stdbool.h>

/* Sensirion SHTC3 on the board's I2C bus (0x70): temperature in °C, relative humidity in %.
 * False if the sensor doesn't answer or a CRC fails. Sets the sensor up on first use and puts
 * it back to sleep after each reading. Not thread-safe: call from one task. */
bool bsp_shtc3_read(float *temp_c, float *rh);
