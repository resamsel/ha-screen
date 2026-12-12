/* Battery level from the board's AXP2101 power management chip (issue #133) */
#include "bsp_battery.h"
#include "bsp_i2c.h"
#include "esp_log.h"

static const char *TAG = "bsp_bat";

#define AXP_STATUS1     0x00   /* bit 5: VBUS good, bit 3: battery present */
#define AXP_GAUGE_EN    0x18   /* bit 3: fuel gauge on */
#define AXP_ADC_EN      0x30   /* bit 0: battery voltage measurement on */
#define AXP_VBAT_H      0x34   /* battery voltage in mV, 14 bits: H[5:0] L[7:0] */
#define AXP_VBAT_L      0x35
#define AXP_BAT_PERCENT 0xA4

static i2c_master_dev_handle_t s_dev;

static bool rd(uint8_t reg, uint8_t *v)
{
    return i2c_master_transmit_receive(s_dev, &reg, 1, v, 1, 50) == ESP_OK;
}

static bool set_bits(uint8_t reg, uint8_t bits)
{
    uint8_t v;
    if (!rd(reg, &v)) return false;
    if ((v & bits) == bits) return true;
    uint8_t w[2] = { reg, (uint8_t)(v | bits) };
    return i2c_master_transmit(s_dev, w, 2, 50) == ESP_OK;
}

static bool axp_init(void)
{
    if (s_dev) return true;
    i2c_master_bus_handle_t bus = bsp_i2c_init();
    if (i2c_master_probe(bus, BSP_ADDR_AXP2101, 50) != ESP_OK) { ESP_LOGW(TAG, "AXP2101 not found at 0x%02x", BSP_ADDR_AXP2101); return false; }
    i2c_device_config_t dc = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = BSP_ADDR_AXP2101, .scl_speed_hz = 400000 };
    if (i2c_master_bus_add_device(bus, &dc, &s_dev) != ESP_OK) { s_dev = NULL; return false; }
    if (!set_bits(AXP_ADC_EN, 0x01) || !set_bits(AXP_GAUGE_EN, 0x08)) ESP_LOGW(TAG, "AXP2101: couldn't turn the gauge on");
    return true;
}

bool bsp_battery_read(float *volts, int *percent)
{
    uint8_t st, h, l, pct;
    if (!axp_init() || !rd(AXP_STATUS1, &st)) return false;
    if (!(st & 0x08)) return false;                        /* no battery */
    if (!rd(AXP_VBAT_H, &h) || !rd(AXP_VBAT_L, &l) || !rd(AXP_BAT_PERCENT, &pct)) return false;
    *volts = (((h & 0x3F) << 8) | l) / 1000.0f;
    *percent = pct > 100 ? 100 : pct;
    ESP_LOGI(TAG, "battery %.2f V, %d %%, usb %d", (double)*volts, *percent, (st >> 5) & 1);
    return true;
}

bool bsp_usb_connected(void)
{
    uint8_t st;
    return axp_init() && rd(AXP_STATUS1, &st) && (st & 0x20);
}
