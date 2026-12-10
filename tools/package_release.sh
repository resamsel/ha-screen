#!/bin/sh
# tools/package_release.sh <waveshare|thingpulse|amoled|epaper> <dist-dir>
# Copies one board's build into dist-dir under its release asset names, plus a merged image
# for the first USB flash (written at 0x0). mdi_icons.bin is shared by all boards.
set -e
board=$1; dist=$2
[ -n "$dist" ] || { echo "usage: $0 <waveshare|thingpulse|amoled|epaper> <dist-dir>" >&2; exit 1; }
mkdir -p "$dist"
case "$board" in
waveshare)  b=build;            chip=esp32c6; pre=ha-screen; parts= ;;
thingpulse) b=build-thingpulse; chip=esp32;   pre=ha-screen-thingpulse; parts=$pre- ;;
amoled)     b=build-amoled;     chip=esp32c6; pre=ha-screen-amoled;     parts=$pre- ;;
epaper)     b=build-epaper;     chip=esp32s3; pre=ha-screen-epaper;     parts=$pre- ;;
*) echo "unknown board '$board'" >&2; exit 1 ;;
esac
cp "$b/lvgl_example.bin" "$dist/$pre.bin"
cp "$b/bootloader/bootloader.bin" "$dist/${parts}bootloader.bin"
cp "$b/partition_table/partition-table.bin" "$dist/${parts}partition-table.bin"
cp "$b/ota_data_initial.bin" "$dist/${parts}ota_data_initial.bin"
cp main/mdi_icons.bin "$dist/"
(cd "$b" && python -m esptool --chip "$chip" merge_bin -o "$OLDPWD/$dist/$pre-full.bin" "@flash_args")
