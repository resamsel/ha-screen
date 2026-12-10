#!/bin/sh
# Waveshare ESP32-S3-ePaper-1.54 build: own build dir, sdkconfig and component lock.
# sdkconfig.defaults.esp32s3 (picked by the target) sets the board.
exec idf.py -B build-epaper -D IDF_TARGET=esp32s3 -D SDKCONFIG=sdkconfig.epaper -D DEPENDENCIES_LOCK=dependencies.lock.esp32s3 "$@"
