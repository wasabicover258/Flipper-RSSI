#!/usr/bin/env sh
# Host unit tests for the FAP core and the firmware core (no Flipper, no board needed).
# Needs a C11 compiler: CC=gcc, CC=clang, or the default "python -m ziglang cc".
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CC="${CC:-python -m ziglang cc}"
FLAGS="-std=c11 -Wall -Wextra -Werror -pedantic -Wshadow -g -fsanitize=undefined"
mkdir -p "$ROOT/build"
cd "$ROOT/src"
$CC $FLAGS -o "$ROOT/build/test_core" \
    fap/tests/test_core.c fap/protocol.c fap/ap_table.c fap/rssi_filter.c fap/session.c fap/sta_table.c fap/beep.c
$CC $FLAGS -o "$ROOT/build/test_firmware" \
    firmware/tests/test_firmware.c firmware/tests/wifi_scan_mock.c firmware/uart_protocol.c firmware/app_main.c firmware/beacon_parse.c firmware/sta_track.c \
    fap/protocol.c fap/ap_table.c fap/rssi_filter.c fap/session.c fap/sta_table.c fap/beep.c
echo "== FAP core";      "$ROOT/build/test_core"
echo "== Firmware core + integration"; "$ROOT/build/test_firmware"

# UI layout test: renders every FAP screen with MOCK data through the real view code and the
# Flipper fonts (extracted from the local ufbt SDK, not stored in the repo) and fails if anything
# is drawn outside 128x64. Skipped when no ufbt SDK is installed (e.g. in CI).
U8G2="${UFBT_HOME:-$HOME/.ufbt}/current/lib/libu8g2.a"
if [ -f "$U8G2" ]; then
    python -X utf8 -I "$ROOT/tools/ui_preview/extract_fonts.py" "$U8G2" "$ROOT/build/ui_fonts.h" > /dev/null
    $CC $FLAGS -DUI_HOST_PREVIEW -I "$ROOT/build" -o "$ROOT/build/ui_preview" \
        fap/tests/ui_preview.c fap/tests/host_canvas.c fap/views.c fap/ui.c \
        fap/protocol.c fap/ap_table.c fap/rssi_filter.c fap/session.c fap/sta_table.c fap/beep.c
    mkdir -p "$ROOT/build/ui_pbm"
    echo "== UI layout (mock data)"
    "$ROOT/build/ui_preview" "$ROOT/build/ui_pbm" > "$ROOT/build/ui_preview.out" || { cat "$ROOT/build/ui_preview.out"; exit 1; }
    tail -1 "$ROOT/build/ui_preview.out"
    python -X utf8 -I "$ROOT/tools/ui_preview/pbm_to_png.py" "$ROOT/build/ui_pbm" "$ROOT/build/ui_png" > /dev/null
else
    echo "== UI layout: skipped (no ufbt SDK at $U8G2)"
fi

# Windows only: firmware simulator + serial test tool end to end (no hardware)
case "$(uname -s 2>/dev/null)" in
MINGW*|MSYS*|CYGWIN*)
    $CC -std=c11 -Wall -Wextra -Werror -O1 -o "$ROOT/build/wrf_sim.exe" \
        firmware/tests/sim_main.c firmware/tests/wifi_scan_mock.c firmware/uart_protocol.c firmware/app_main.c \
        firmware/sta_track.c firmware/beacon_parse.c
    echo "== Serial test tool vs. simulator"
    python -X utf8 -I "$ROOT/tools/wrf_serial_test.py" --sim "$ROOT/build/wrf_sim.exe" --track-seconds 4 --sta-seconds 6 --sta-track-seconds 4 \
        --log "$ROOT/build/sim_test.log" > "$ROOT/build/sim_test.out" || { cat "$ROOT/build/sim_test.out"; exit 1; }
    tail -1 "$ROOT/build/sim_test.out"
    ;;
esac
