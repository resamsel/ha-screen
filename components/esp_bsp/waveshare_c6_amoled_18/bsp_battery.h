#pragma once
#include <stdbool.h>

/* Battery voltage in volts and charge level 0..100 from the AXP2101; false without a battery
 * or when the AXP2101 doesn't answer. */
bool bsp_battery_read(float *volts, int *percent);

/* True while USB power is present (the AXP2101's VBUS good flag) */
bool bsp_usb_connected(void);
