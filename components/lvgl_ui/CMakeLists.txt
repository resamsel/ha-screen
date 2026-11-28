# Waveshare demo UI (unused by main/); it needs the QMI8658, so it is left out on boards without one
if(IDF_TARGET STREQUAL "esp32")
    idf_component_register()
    return()
endif()
file(GLOB_RECURSE SRC_FILES "*.c")


idf_component_register(SRCS ${SRC_FILES}
                    INCLUDE_DIRS "."
                    REQUIRES "lvgl__lvgl" "esp_bsp" "freertos" "spi_flash"  "driver" "esp_hw_support" "espressif__esp_lvgl_port")
