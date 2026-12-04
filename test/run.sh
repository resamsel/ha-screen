#!/bin/sh
# Host tests for the layout parser; run inside the IDF image:
#   docker run --rm -v "$PWD":/project -w /project espressif/idf:v5.3.2 sh test/run.sh
set -e
J=/opt/esp/idf/components/json/cJSON
gcc -std=c11 -Wall -Werror -DLAYOUT_HOST -I main -I $J main/layout.c $J/cJSON.c test/layout_test.c -lm -o /tmp/layout_test
gcc -std=c11 -Wall -Werror -DLAYOUT_HOST -DLAYOUT_GRID=1 -I main -I $J main/layout.c main/grid.c $J/cJSON.c test/layout_grid_test.c -lm -o /tmp/layout_grid_test
/tmp/layout_grid_test
/tmp/layout_test
gcc -std=c11 -Wall -Werror -I main main/names.c main/tz.c test/names_test.c -o /tmp/names_test
/tmp/names_test
gcc -std=c11 -Wall -Werror -I main main/icon_rule.c test/icon_rule_test.c -o /tmp/icon_rule_test
/tmp/icon_rule_test
gcc -std=c11 -Wall -Werror -I main -I $J main/live.c $J/cJSON.c test/live_test.c -lm -o /tmp/live_test
/tmp/live_test
gcc -std=c11 -Wall -Werror -I main main/notify.c test/notify_test.c -o /tmp/notify_test
/tmp/notify_test
gcc -std=c11 -Wall -Werror -I main main/ota_ref.c test/ota_ref_test.c -o /tmp/ota_ref_test
/tmp/ota_ref_test
gcc -std=c11 -Wall -Werror -I main main/screen.c test/screen_test.c -o /tmp/screen_test
/tmp/screen_test
gcc -std=gnu11 -Wall -Werror -I main main/cal_parse.c test/cal_parse_test.c -o /tmp/cal_parse_test
TZ=UTC /tmp/cal_parse_test
gcc -std=c11 -Wall -Werror -I main main/imu.c test/imu_test.c -lm -o /tmp/imu_test
/tmp/imu_test
gcc -std=c11 -Wall -Werror -I main -I $J main/theme.c main/json_keep.c $J/cJSON.c test/theme_test.c -lm -o /tmp/theme_test
/tmp/theme_test
gcc -std=c11 -Wall -Werror -I main main/json_keep.c test/json_keep_test.c -o /tmp/json_keep_test
/tmp/json_keep_test
gcc -std=c11 -Wall -Werror -I main main/curve.c test/curve_test.c -lm -o /tmp/curve_test
/tmp/curve_test
gcc -std=c11 -Wall -Werror -I main main/grid.c test/grid_test.c -o /tmp/grid_test
/tmp/grid_test
gcc -std=c11 -Wall -Werror -DLAYOUT_HOST -DLAYOUT_GRID=1 -I main -I $J main/layout.c main/grid.c main/grid_page.c $J/cJSON.c test/grid_page_test.c -lm -o /tmp/grid_page_test
/tmp/grid_page_test
gcc -std=c11 -Wall -Werror -I main main/touchfx.c test/touchfx_test.c -o /tmp/touchfx_test
/tmp/touchfx_test
gcc -std=c11 -Wall -Werror -I main main/wx_layout.c test/wx_layout_test.c -o /tmp/wx_layout_test
/tmp/wx_layout_test
