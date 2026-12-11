/* Battery: ADC1 channel 3 (GPIO 4) behind a 1:2 divider, as in Waveshare's factory firmware;
 * 3.0 V = 0 %, 4.12 V = 100 % (linear). */
#include "bsp_battery.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_log.h"
#include "driver/usb_serial_jtag.h"
#include "driver/gpio.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp_board.h"

#define BAT_CHAN    ADC_CHANNEL_3
#define BAT_EMPTY_V 3.0f
#define BAT_FULL_V  4.12f
#define BAT_SAMPLES 8

static const char *TAG = "bsp_bat";
static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static bool s_init, s_ok;

static void bat_init(void)
{
    s_init = true;
    adc_oneshot_unit_init_cfg_t unit = { .unit_id = ADC_UNIT_1 };
    adc_oneshot_chan_cfg_t chan = { .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    adc_cali_curve_fitting_config_t cal = { .unit_id = ADC_UNIT_1, .chan = BAT_CHAN,
                                            .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12 };
    if (adc_oneshot_new_unit(&unit, &s_adc) != ESP_OK ||
        adc_oneshot_config_channel(s_adc, BAT_CHAN, &chan) != ESP_OK ||
        adc_cali_create_scheme_curve_fitting(&cal, &s_cali) != ESP_OK) {
        ESP_LOGW(TAG, "battery ADC unavailable");
        return;
    }
    s_ok = true;
}

bool bsp_battery_read(float *volts, int *percent)
{
    if (!s_init) bat_init();
    if (!s_ok) return false;
    int sum = 0, n = 0;
    for (int i = 0; i < BAT_SAMPLES; i++) {
        int raw, mv;
        if (adc_oneshot_read(s_adc, BAT_CHAN, &raw) == ESP_OK &&
            adc_cali_raw_to_voltage(s_cali, raw, &mv) == ESP_OK) { sum += mv; n++; }
    }
    if (!n) return false;
    float v = 2.0f * sum / n / 1000.0f;
    int p = (int)((v - BAT_EMPTY_V) / (BAT_FULL_V - BAT_EMPTY_V) * 100.0f + 0.5f);
    ESP_LOGI(TAG, "battery %.2f V, usb %d", v, bsp_usb_connected());
    *volts = v;
    *percent = p < 0 ? 0 : p > 100 ? 100 : p;
    return true;
}

bool bsp_usb_connected(void) { return usb_serial_jtag_is_connected(); }

void bsp_power_off(void)
{
    while (gpio_get_level(BSP_BUTTON2_GPIO) == 0) vTaskDelay(pdMS_TO_TICKS(20));   /* PWR let go */
    vTaskDelay(pdMS_TO_TICKS(100));   /* debounce: no wake from the release */
    ESP_LOGI(TAG, "power off");
    gpio_set_level(BSP_PIN_VBAT_PWR, 0);
    gpio_set_level(BSP_PIN_EPD_PWR, 1);         /* panel off: the picture stays */
    vTaskDelay(pdMS_TO_TICKS(500));
    /* still here: USB power. Sleep until PWR, with the power-hold kept low meanwhile */
    ESP_LOGI(TAG, "still powered (USB): deep sleep until PWR");
    gpio_hold_en(BSP_PIN_VBAT_PWR);
    gpio_hold_en(BSP_PIN_EPD_PWR);
    gpio_deep_sleep_hold_en();
    esp_sleep_enable_ext0_wakeup(BSP_BUTTON2_GPIO, 0);
    esp_deep_sleep_start();
}
