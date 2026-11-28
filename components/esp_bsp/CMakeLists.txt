# One driver set per board; the target picks it (idf.py set-target)
if(IDF_TARGET STREQUAL "esp32")
    set(BOARD_DIR "thingpulse_epulse_35")
    set(BOARD_REQUIRES "esp_lcd" "driver" "nvs_flash" "lwip" "esp_wifi")
else()
    set(BOARD_DIR "waveshare_c6_147")
    set(BOARD_REQUIRES "esp_lcd" "driver" "esp_adc" "esp_lcd_jd9853" "esp_lcd_touch_axs5106" "fatfs" "nvs_flash" "lwip" "esp_wifi")
endif()
file(GLOB SRC_FILES "${BOARD_DIR}/*.c")

idf_component_register(SRCS ${SRC_FILES}
                    INCLUDE_DIRS "${BOARD_DIR}"
                    REQUIRES ${BOARD_REQUIRES})
