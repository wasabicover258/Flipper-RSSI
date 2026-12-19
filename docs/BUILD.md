# Building and testing

## Requirements

- Python 3.10+
- `ufbt` (Flipper SDK + ARM toolchain): `python -m pip install --user ufbt`
- host C compiler for the tests: gcc, clang or `python -m pip install --user ziglang` (default in the script)
- Node.js for the web flasher test

## Building the FAP

```powershell
cd src\fap
python -m ufbt update          # once: SDK of the release channel (tested: 1.5.1, API 88.2)
python -m ufbt                 # result: src\fap\dist\wifi_rssi_finder.fap
```

Tested build 0.4.0 (2026-12-19): SDK 1.5.1, `APPCHK` Target 7 / API 88.2, no blocked symbols, no compiler warnings,
`wifi_rssi_finder-0.4.0-api88.2.fap` 58 476 bytes, SHA-256
`b334894a2d53272ebe7fbe39c919496aab0fb8307e853dd791d3e0e002ba241b` (`dist/SHA256SUMS.txt`).
The FAP version is in `src/fap/views.h` (`APP_VERSION`) and `application.fam`.
The ufbt build is **not bit-reproducible**: two builds of the same sources have the same size but differ in
content (checked 2026-12-15), so a rebuild will not match this hash. The hash identifies the published file.

For Momentum / Official 1.4.3 (API 87.x) you have to build against the SDK of that firmware:
`python -m ufbt update --url <SDK zip URL>` or `--local <SDK.zip>` (SDK zip from the release of that
firmware). **Not built/tested yet.**

Notes:
- `strtok`, `strcat`, `strnlen` are blocked in the official firmware and are not used.
- `application.fam` lists the sources explicitly, so `tests/` (with `main()`) does not end up in the FAP.
- The beep uses only the notification service (`notification_message_block`), no direct speaker access.

## Installing (only after hardware test plan steps 1–3)

```powershell
cd src\fap
python -m ufbt launch          # install via USB and start
```
or copy `wifi_rssi_finder.fap` to `SD/apps/GPIO/` with qFlipper.
The original app `5ghost_wifi_lab` stays installed next to it; do not run both at the same time.

## Host tests

```powershell
sh tools/run_tests.sh
```
With another compiler: `CC=gcc sh tools/run_tests.sh`.
Expected (0.3.0): `372 passed, 0 failed` (FAP core), `450 passed, 0 failed` (firmware + integration),
`31 screens, 0 with layout errors` (UI, only with a ufbt SDK) and on Windows `32 OK, 0 WARN, 0 FAIL`
(test tool against the simulator). Web flasher: `node tools/test_webflasher.mjs` → `37 passed, 0 failed`.

Covered: MAC/IDENT/AP/AP2/RSSI parsers incl. hidden SSID, `|` in the SSID, non-ASCII,
too long lines, invalid channels/MACs; AP table (mesh with the same SSID, expiry, capacity);
filter (median/mean, outliers, missing values ≠ 0 dBm, trend, peak hold, ring buffer);
session state machine (probe, scan, tracking, stop during a sweep, timeouts, `SCAN:ERR`,
fallback on `ERR:` for `RSSI_START`); firmware parser/formatter and an end-to-end test
FAP session ↔ firmware over an in-memory link.

Since 0.2.0 also: station parser (`STA2:`/`STAS:`, field rules), the FAP's station table (order,
expiry, RSSI age), session in station mode (old/other firmware, waiting, no response, end, rejection,
busy, keep-alive), firmware assignment of all frame kinds, table full/replacement, integration FAP ↔ firmware
with mock frames, unplugging and return. UI layout: all views with mock data in the host renderer
(`docs/UI.md`).

Since 0.3.0 also: beep mapping (ends, clamping, monotonic, every 2 dB audible, invalid values silent, age
limits), station search in the session (start, `STAS:END`/late `STA2:` ignored, foreign values ignored,
`RSSI:END` restart, keep-alive, stop and resume with the table kept, `ERR:RSSI_START`, AP search afterwards,
firmware without `rssi_track`), end to end against the firmware core with frames sent by the station and by the
AP (only the station's own frames count). The mock radio now also feeds injected frames into the RSSI search,
using the same transmitter-address rule as the Ameba backend.

Not covered (only checkable on hardware): `uart_client.c`, `storage.c`, input handling and the beep thread in
`wifi_rssi_finder.c`, the real display, the speaker.

## Firmware (BW16) – build only

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1
```
- Tool: `tools/arduino-cli/arduino-cli.exe` 1.6.0, package `realtek:AmebaD@3.1.7`
  (index `https://github.com/Ameba-AIoT/ameba-arduino-d/raw/master/Arduino_package/package_realtek_amebad_index.json`),
  FQBN `realtek:AmebaD:Ai-Thinker_BW16`.
- The package is installed into a short working folder (default `%TEMP%\wrfbuild`), because the
  package's GCC 6.5 fails on Windows paths over 260 characters. Your own `%LOCALAPPDATA%\Arduino15` stays untouched.
- Output: `dist/firmware/` with the three images that get flashed (`km0_boot_all.bin`, `km4_boot_all.bin`,
  `km0_km4_image2.bin`), the flash loader for the web flasher, `application.axf` and `SHA256SUMS.txt`.
- Expected for 0.2.0: `km0_km4_image2.bin` 675 840 bytes, SHA-256 `fcf5ce6010df56c181059feb28580f8dfa9e2565e3df524c6581b8ac12bc48d5`
  (all hashes: `dist/firmware/SHA256SUMS.txt`). The firmware did not change in 0.3.0.
- The script **never** calls `upload`. Flashing: `tools/flash_firmware.ps1`, see `docs/FLASH_AND_TEST.md`.

## Test tool and simulator

On Windows, `tools/run_tests.sh` also builds `build/wrf_sim.exe` (firmware core + mock radio over stdin/stdout)
and runs `tools/wrf_serial_test.py --sim` against it. Expected: `32 OK, 0 WARN, 0 FAIL`.
On the real board: `python tools/wrf_serial_test.py --port COMx` (needs `pyserial`).
