#include "bsp_i2c.h"
#include "esp_io_expander_tca9554.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "bsp_i2c";
static bsp_variant_t s_variant = BSP_VARIANT_UNKNOWN;

bsp_variant_t bsp_variant(void) { return s_variant; }

/* Also the battery's way to the AXP2101 (bsp_battery.c): the bus is made once */
i2c_master_bus_handle_t bsp_i2c_init(void)
{
    static i2c_master_bus_handle_t bus;
    if (bus) return bus;
    i2c_master_bus_config_t cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = I2C_NUM_0,
        .scl_io_num = BSP_PIN_I2C_SCL,
        .sda_io_num = BSP_PIN_I2C_SDA,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = 1,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &bus));

    /* panel and touch reset through the IO expander, before either is set up */
    esp_io_expander_handle_t exp = NULL;
    if (esp_io_expander_new_i2c_tca9554(bus, ESP_IO_EXPANDER_I2C_TCA9554_ADDRESS_000, &exp) == ESP_OK) {
        esp_io_expander_set_dir(exp, BSP_EXP_LCD_RST | BSP_EXP_TP_RST, IO_EXPANDER_OUTPUT);
        esp_io_expander_set_level(exp, BSP_EXP_LCD_RST | BSP_EXP_TP_RST, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        esp_io_expander_set_level(exp, BSP_EXP_LCD_RST | BSP_EXP_TP_RST, 1);
        vTaskDelay(pdMS_TO_TICKS(200));   /* the touch controller answers after ~200 ms */
    } else ESP_LOGE(TAG, "TCA9554 not found");

    /* the touch controller tells the variant apart (as Waveshare's BSP does) */
    if (i2c_master_probe(bus, BSP_ADDR_CST820, 100) == ESP_OK) s_variant = BSP_VARIANT_V2_CO5300;
    else if (i2c_master_probe(bus, BSP_ADDR_FT3168, 100) == ESP_OK) s_variant = BSP_VARIANT_V1_SH8601;
    else {
        s_variant = BSP_VARIANT_V2_CO5300;   /* the panel still works without touch */
        ESP_LOGE(TAG, "no touch controller at 0x%02x or 0x%02x", BSP_ADDR_CST820, BSP_ADDR_FT3168);
    }
    ESP_LOGI(TAG, "board variant %s", s_variant == BSP_VARIANT_V1_SH8601 ? "V1 (SH8601 + FT3168)" : "V2 (CO5300 + CST820)");
    return bus;
}
