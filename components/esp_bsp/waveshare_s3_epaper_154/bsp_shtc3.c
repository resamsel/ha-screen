/* SHTC3: wake, measure (normal mode, T first, no clock stretching), read, sleep */
#include "bsp_shtc3.h"
#include "bsp_i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#define SHTC3_ADDR 0x70
static const char *TAG = "bsp_shtc3";
static i2c_master_dev_handle_t s_dev;

static esp_err_t cmd(uint16_t c)
{
    uint8_t b[2] = { c >> 8, c & 0xFF };
    return i2c_master_transmit(s_dev, b, 2, 50);
}

static uint8_t crc8(const uint8_t *d)   /* poly 0x31, init 0xFF, over 2 bytes */
{
    uint8_t crc = 0xFF;
    for (int i = 0; i < 2; i++) {
        crc ^= d[i];
        for (int b = 0; b < 8; b++) crc = crc & 0x80 ? (crc << 1) ^ 0x31 : crc << 1;
    }
    return crc;
}

bool bsp_shtc3_read(float *temp_c, float *rh)
{
    if (!s_dev) {
        i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = SHTC3_ADDR,
                                   .scl_speed_hz = 100000 };
        if (i2c_master_bus_add_device(bsp_i2c_init(), &dc, &s_dev) != ESP_OK) return false;
    }
    uint8_t r[6];
    if (cmd(0x3517) != ESP_OK) { ESP_LOGW(TAG, "no answer"); return false; }   /* wake up */
    vTaskDelay(pdMS_TO_TICKS(1));
    bool ok = cmd(0x7866) == ESP_OK;                                            /* measure */
    if (ok) { vTaskDelay(pdMS_TO_TICKS(15)); ok = i2c_master_receive(s_dev, r, 6, 50) == ESP_OK; }
    cmd(0xB098);                                                                /* sleep */
    if (!ok || crc8(r) != r[2] || crc8(r + 3) != r[5]) { ESP_LOGW(TAG, "read failed"); return false; }
    *temp_c = -45.0f + 175.0f * ((r[0] << 8) | r[1]) / 65536.0f;
    *rh = 100.0f * ((r[3] << 8) | r[4]) / 65536.0f;
    ESP_LOGI(TAG, "%.1f C, %.1f %%RH", *temp_c, *rh);
    return true;
}
