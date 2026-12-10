#pragma once
#include <stdbool.h>

/* Battery voltage in volts and charge level 0..100; false if the ADC couldn't be read.
 * Initialises the ADC on first use. */
bool bsp_battery_read(float *volts, int *percent);

/* True while a USB host (computer, hub) is talking to the USB port. The board has no VBUS
 * sense line (VBUS only feeds the charger, whose STAT pin drives the LED), so a plain USB
 * charger reads as false. */
bool bsp_usb_connected(void);
