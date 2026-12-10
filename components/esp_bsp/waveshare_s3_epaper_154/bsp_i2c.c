#include "bsp_i2c.h"

/* Creates the bus on the first call; later calls return the same bus (main.c and bsp_shtc3.c) */
i2c_master_bus_handle_t bsp_i2c_init(void)
{
    static i2c_master_bus_handle_t bus;
    if (bus) return bus;
    i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = 0,
        .scl_io_num = BSP_PIN_I2C_SCL,
        .sda_io_num = BSP_PIN_I2C_SDA,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));
    return bus;
}
