#!/bin/sh
# ThingPulse build: own build dir, sdkconfig and component lock, so the Waveshare's stay untouched
exec idf.py -B build-thingpulse -D IDF_TARGET=esp32 -D SDKCONFIG=sdkconfig.thingpulse -D DEPENDENCIES_LOCK=dependencies.lock.esp32 "$@"
