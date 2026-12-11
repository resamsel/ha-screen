#pragma once
#include <stdbool.h>

/* Battery voltage in volts and charge level 0..100; false if the ADC couldn't be read.
 * Initialises the ADC on first use. */
bool bsp_battery_read(float *volts, int *percent);

/* True while a USB host (computer, hub) is talking to the USB port. The board has no VBUS
 * sense line (VBUS only feeds the charger, whose STAT pin drives the LED), so a plain USB
 * charger reads as false. */
bool bsp_usb_connected(void);

/* Power off (issue #124): drops the battery power-hold (GPIO 17), which turns the board off
 * when it runs from battery; PWR turns it on again. With USB power the board stays powered,
 * so it goes to deep sleep instead and PWR wakes it (a restart). Waits for PWR to be let go
 * first, as holding it keeps the board powered. Never returns. */
void bsp_power_off(void);
