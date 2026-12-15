# Test matrix

State 0.3.0 (app) / 0.2.0 (firmware), 2026-12-15. **Host/mock/simulator** means: on the PC without a board and
without a Flipper. That says nothing about whether the radio chip really receives the frames, or how the beep
sounds on the Flipper's speaker. **Hardware** is listed separately.

## Automatic (host, mock, simulator)

| Area | Tool | Kind | Result 0.3.0 |
|---|---|---|---|
| FAP core: parser, AP table, filter, session, stations, beep mapping, station search | `build/test_core` | unit + mock UART | 372 passed, 0 failed |
| Firmware core: commands, formats, beacon parser, station assignment, states | `build/test_firmware` | unit + mock radio | 450 passed (incl. integration), 0 failed |
| Integration FAP session ↔ firmware core (scan, search, stations, station search, unplug, return) | `build/test_firmware` | in-memory link, mock frames | included in the 450, passed |
| UI layout: 31 states of all views (incl. station search, beep on/off, silent station) | `build/ui_preview` | host renderer, **mock data**, real Flipper fonts | 31 images, 0 layout errors |
| Test tool ↔ firmware simulator (incl. stations and station search) | `tools/wrf_serial_test.py --sim` | simulator, synthetic `SIM` stations | 32 OK, 0 WARN, 0 FAIL |
| Web flasher protocol and error cases; simulator station lines; beep tables = `beep.c`; station stream | `node tools/test_webflasher.mjs` | protocol simulator | 37 passed, 0 failed |
| Web page in simulator mode (`?sim=1`): identify, scan, stations, “Track” of a station | browser | simulator | checked by hand: `STA_STOP`, then `RSSI_START <station MAC> <channel>`, values arrive, no console errors |
| FAP build | `ufbt` (SDK 1.5.1, API 88.2) | compiler + APPCHK | no warnings or errors |
| Firmware build | `tools/build_firmware.ps1` | compiler | unchanged since 0.2.0 |

Important error cases covered: no results, UART timeout (no `STAS:` line), board unplugged and back,
table full, unknown/old firmware (feature missing), original firmware (`STA:` lines),
invalid lines (group MAC, wrong evidence, RSSI without age, `last` > `first`, frames 0),
rejection `ERR:STA_START:*`, firmware end `STAS:END`, busy during a sweep, mode change
stations → RSSI search, shutdown sends `STA_STOP`. New in 0.3.0: station search without station overview
(refused), without `rssi_track` (refused), `RSSI:END` during a station search (restarted), `ERR:RSSI_START`
(error), late `STA2:` lines after the switch (ignored), frames sent *to* the station do not count, silent station
(search keeps running, no `LISTAP` fallback), back to the overview with the table kept, beep: invalid values
silent, monotonic mapping, every 2 dB audible, age limits 3 s / 8 s.

## Hardware

| Test | Firmware / FAP | Result |
|---|---|---|
| Web flasher writes the firmware to the 5Ghost board | 0.1.0 | passed according to the user (no log) |
| Scan 2.4 + 5 GHz, RSSI search on the Flipper | 0.1.0 / 0.1.0 | “works very well” according to the user (no log, no values) |
| Flash of 0.2.0 | 0.2.0 | **not done yet** |
| Station overview (`HARDWARE_TESTPLAN.md` §5) | 0.2.0 / 0.3.0 | **not done yet** |
| Station search with beep (`HARDWARE_TESTPLAN.md` §6) | 0.2.0 / 0.3.0 | **not done yet** |
| Beep on the Flipper speaker, volume setting, on/off | – / 0.3.0 | **not done yet** |
| UI on the real display | – / 0.3.0 | **not done yet** |
| FAP 0.3.0 with the original firmware (stations disabled, beep with compat values) | original / 0.3.0 | **not done yet** |
| `tools/wrf_serial_test.py --port` with stations and station search | 0.2.0 | **not done yet** |

Please record hardware test results with date and log in `CHANGELOG.md` → “Hardware tests”.
