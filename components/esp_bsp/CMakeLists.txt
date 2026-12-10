# One driver set per board. The target picks it, except on the C6: the AMOLED 1.8 shares it with
# the LCD-1.47 and is chosen in its sdkconfig (sdkconfig.defaults.amoled). Requirements are read
# before the sdkconfig exists, so a C6 build requires both C6 boards' drivers; the sources pick one.
if(IDF_TARGET STREQUAL "esp32")
    set(BOARD_DIRS "thingpulse_epulse_35")
    set(BOARD_REQUIRES "esp_lcd" "driver" "nvs_flash" "lwip" "esp_wifi" "espressif__esp_lcd_touch" "espressif__esp_lcd_touch_ft5x06" "atanisoft__esp_lcd_ili9488")
elseif(IDF_TARGET STREQUAL "esp32s3")
    set(BOARD_DIRS "waveshare_s3_epaper_154")
    set(BOARD_REQUIRES "esp_lcd" "driver" "esp_adc" "nvs_flash" "lwip" "esp_wifi" "espressif__esp_lcd_touch")
else()
    if(CONFIG_HA_SCREEN_BOARD_WAVESHARE_C6_AMOLED_18)
        set(BOARD_DIRS "waveshare_c6_amoled_18" "common")
    else()
        set(BOARD_DIRS "waveshare_c6_147" "common")
    endif()
    set(BOARD_REQUIRES "esp_lcd" "driver" "esp_adc" "fatfs" "nvs_flash" "lwip" "esp_wifi"
        "esp_lcd_jd9853" "esp_lcd_touch_axs5106"                                    # LCD-1.47
        "espressif__esp_lcd_touch" "espressif__esp_lcd_sh8601" "espressif__esp_lcd_touch_cst816s"
        "espressif__esp_lcd_touch_ft5x06" "espressif__esp_io_expander_tca9554")     # AMOLED 1.8
endif()
set(SRC_FILES "")
foreach(dir ${BOARD_DIRS})
    file(GLOB dir_srcs "${dir}/*.c")
    list(APPEND SRC_FILES ${dir_srcs})
endforeach()

idf_component_register(SRCS ${SRC_FILES}
                    INCLUDE_DIRS ${BOARD_DIRS}
                    REQUIRES ${BOARD_REQUIRES})
