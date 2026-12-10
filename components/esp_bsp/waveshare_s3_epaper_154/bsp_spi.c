#include "bsp_spi.h"
#include "esp_log.h"

void bsp_spi_init(void)
{
    ESP_LOGI("bsp_spi", "SPI bus init");
    spi_bus_config_t buscfg = {
        .sclk_io_num = BSP_PIN_EPD_SCLK,
        .mosi_io_num = BSP_PIN_EPD_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = BSP_H_RES * BSP_V_RES / 8,   /* one 1-bit frame */
    };
    ESP_ERROR_CHECK(spi_bus_initialize(BSP_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
}
