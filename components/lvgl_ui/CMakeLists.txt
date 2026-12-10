# Waveshare demo UI (unused by main/), written for the LCD-1.47's drivers: left out on the other boards
if(NOT IDF_TARGET STREQUAL "esp32c6" OR CONFIG_HA_SCREEN_BOARD_WAVESHARE_C6_AMOLED_18)
    idf_component_register()
    return()
endif()
file(GLOB_RECURSE SRC_FILES "*.c")


idf_component_register(SRCS ${SRC_FILES}
                    INCLUDE_DIRS "."
                    REQUIRES "lvgl__lvgl" "esp_bsp" "freertos" "spi_flash"  "driver" "esp_hw_support" "espressif__esp_lvgl_port")
