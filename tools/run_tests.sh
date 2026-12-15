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
    fap/tests/test_core.c fap/protocol.c fap/ap_table.c fap/rssi_filter.c fap/session.c
$CC $FLAGS -o "$ROOT/build/test_firmware" \
    firmware/tests/test_firmware.c firmware/tests/wifi_scan_mock.c firmware/uart_protocol.c firmware/app_main.c firmware/beacon_parse.c \
    fap/protocol.c fap/ap_table.c fap/rssi_filter.c fap/session.c
echo "== FAP core";      "$ROOT/build/test_core"
echo "== Firmware core + integration"; "$ROOT/build/test_firmware"

# Windows only: firmware simulator + serial test tool end to end (no hardware)
case "$(uname -s 2>/dev/null)" in
MINGW*|MSYS*|CYGWIN*)
    $CC -std=c11 -Wall -Wextra -Werror -O1 -o "$ROOT/build/wrf_sim.exe" \
        firmware/tests/sim_main.c firmware/tests/wifi_scan_mock.c firmware/uart_protocol.c firmware/app_main.c
    echo "== Serial test tool vs. simulator"
    python -X utf8 -I "$ROOT/tools/wrf_serial_test.py" --sim "$ROOT/build/wrf_sim.exe" --track-seconds 4 \
        --log "$ROOT/build/sim_test.log" > "$ROOT/build/sim_test.out" || { cat "$ROOT/build/sim_test.out"; exit 1; }
    tail -1 "$ROOT/build/sim_test.out"
    ;;
esac
