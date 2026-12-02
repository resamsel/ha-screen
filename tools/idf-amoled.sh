#!/bin/sh
# Waveshare ESP32-C6-Touch-AMOLED-1.8 build: own build dir, sdkconfig and component lock, so the
# LCD-1.47's (same chip) stay untouched. sdkconfig.defaults.amoled picks the board.
exec idf.py -B build-amoled -D IDF_TARGET=esp32c6 -D SDKCONFIG=sdkconfig.amoled \
    -D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.amoled" \
    -D DEPENDENCIES_LOCK=dependencies.lock.amoled "$@"
