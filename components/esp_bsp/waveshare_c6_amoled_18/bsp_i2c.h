#pragma once
#include "driver/i2c_master.h"
#include "bsp_board.h"

typedef enum { BSP_VARIANT_UNKNOWN, BSP_VARIANT_V1_SH8601, BSP_VARIANT_V2_CO5300 } bsp_variant_t;

/* The I2C bus; also resets the panel and touch controller (TCA9554) and detects the variant */
i2c_master_bus_handle_t bsp_i2c_init(void);
bsp_variant_t bsp_variant(void);
