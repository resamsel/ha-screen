# For more information about build system see
# https://docs.espressif.com/projects/esp-idf/en/latest/api-guides/build-system.html
# The following five lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.5)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# tools/idf-thingpulse.sh passes its own component lock (-D DEPENDENCIES_LOCK=...)
if(DEFINED DEPENDENCIES_LOCK)
    idf_build_set_property(DEPENDENCIES_LOCK "${DEPENDENCIES_LOCK}")
endif()
# include/: lv_assert_restart.h, LVGL's assert handler (CONFIG_LV_ASSERT_HANDLER_INCLUDE)
idf_build_set_property(INCLUDE_DIRECTORIES "${CMAKE_CURRENT_LIST_DIR}/include" APPEND)
project(lvgl_example)