# Changelog

## 0.4.0 – 2026-12-19 (Flipper app only; no firmware change)

### Runs on the stock PINGEQUA 5Ghost firmware (both apps, one firmware)

The app now speaks the official 5Ghost board firmware's own UART dialect, so the **unmodified** PINGEQUA
firmware serves both the original *5Ghost WiFi Lab* app and this one. Nothing in the PINGEQUA firmware is
changed or removed, and no attack features are added. The board firmware is PINGEQUA's closed/GPLv3-upstream
firmware; it is not rebuilt, patched or redistributed here.

- **Firmware detection:** an `IDENT:` with single-letter `caps` and no wrf/2 `feat=` words is treated as the
  official firmware. The capability letter `R` (Signal Radar, firmware ≥ 3.0.0) enables the RSSI search and the
  station overview.
- **RSSI search via `RADAR`:** on the official firmware the app sends `RADAR W <mac> <ch>` (AP) or
  `RADAR S <mac> <ch>` (station) and reads the `RADAR:<rssi>|<pkts>|<age_ms>` stream (~10 Hz) into the same
  smoothing / trend / peak / history / beep pipeline. On the WRF firmware it keeps using `RSSI_START`.
- **Station overview via `STASCAN`:** on the official firmware the app sends `STASCAN <bssid> <ch> 8` and reads
  the one-shot `STA:<idx>|<mac>|<rssi>|<frames>` … `STA:OK` client list. On the WRF firmware it keeps using the
  continuous `STA_START` observation.
- **Stop:** `STOP` ends the RADAR stream / STASCAN on the official firmware; `RSSI_STOP` / `STA_STOP` stay for WRF.
  No `PING` keep-alive is sent on the official firmware (it streams RADAR until `STOP`).
- Board-info shows the active backend (`compat (LISTAP)` / `fast (RSSI_START)` / `radar (RADAR)`); the search
  screen shows the rate (`1/11s` / `2/s` / `10/s`).
- **Web page rebuilt around the stock firmware:** step 1 links to the official PINGEQUA flasher
  (`flash.pingequa.com`, their firmware is not re-hosted), step 2 downloads this app. The USB test console is now
  firmware-aware (RADAR / STASCAN on the official firmware), the simulator gained a stock-firmware mode
  (`?sim=1`), and the Web-Serial flasher for our own open WRF firmware moved to an "advanced" section.
- Tests: +RADAR / STASCAN parser and session tests (host) and a stock-firmware protocol test (web flasher).

## 0.3.1 – 2026-12-16 (Flipper app only; firmware stays 0.2.0)

- The display stays lit the whole time the app is open (`sequence_display_backlight_enforce_on` at
  start, `…_enforce_auto` on exit) – useful while you walk around searching by ear. No effect on the
  original app or other apps once this one closes.
- Channel map: the quietest channel is marked (underlined and shown in the status bar as “quiet N”).
  2.4 GHz uses the least congested of 1/6/11 counting overlapping neighbours; 5 GHz uses the seen
  channel with the fewest APs.
- FAP 0.3.1: SHA-256 `847fd72e5877488b…`, built with SDK 1.5.1 / API 88.2, no warnings. Tests unchanged
  (372 / 450 / 31 screens / 32 OK / 37).

Note: a Flipper message like “App can't be opened / API mismatch” at launch comes from the Flipper's own
firmware, not from this app. It means the installed Flipper firmware is older than the one the FAP was
built for (API 88.2, Official 1.5.x). Fix: update the Flipper firmware to Official 1.5.x, or rebuild the
FAP against the SDK of your firmware (`docs/BUILD.md`). It is not related to our BW16 board firmware.

## 0.3.0 – 2026-12-15 (Flipper app only; firmware stays 0.2.0)

### RSSI search for stations
- Station details: OK starts an RSSI search for this station. The app sends `RSSI_START <station MAC> <AP channel>`;
  the firmware already counts every frame whose transmitter address (address 2) is the target, so **no firmware
  change and no reflash** is needed (works with WRF firmware 0.1.0 and later; the station list itself needs 0.2.0).
- Back from a station search stops the stream (`RSSI_STOP`) and resumes the station overview of the same AP;
  the table is kept (`session_sta_resume`).
- If the firmware ends the stream (`RSSI:END`) during a station search, the app restarts it instead of falling
  back to `LISTAP` (a station is not in the AP list). `ERR:RSSI_START` shows an error.
- The search screen shows “STA xx:xx:xx” as the title and the full MAC; values count as old after 8 s for a
  station (3 s for an AP), because stations send in bursts.
- Web page: a “Track” button per station, same behaviour.

### Search beep
- New `src/fap/beep.c/.h`: RSSI → tone. −95 dBm and weaker: 440 Hz every 1200 ms; −35 dBm and stronger:
  1960 Hz every 90 ms; 13 steps, linear in between, every 2 dB audible. Tone length 30–60 ms.
- Played by a separate thread through the notification service, so the Flipper's volume setting applies.
  Only while the search screen is open and a usable value exists; silent otherwise.
- Left/Right on the search screen switches the beep on or off; Settings → “Search beep”; saved (`sound=`).
- Web page: the same mapping (`site/js/beep.js`, checked against `beep.c` by the web test) with WebAudio,
  checkbox “Beep while tracking”.

### English
- All texts of the app, the web page, the flasher messages, `wrf_serial_test.py`, the PowerShell scripts,
  the workflow and all documents are in English now.
- CSV header column `bssid` is now `target` (it can hold a station MAC).
- `flash_firmware.ps1` also accepts an English `RECOVERY.md` entry (ISO date, “success”).

### Fixes
- `session_stop` sets the mode before sending `RSSI_STOP`, so the `RSSI:END` answer cannot restart a station stream.

### Tests (all without hardware)
- FAP core 372/372 (new: beep mapping, station search, resume, restart, errors), firmware + integration 450/450
  (new: station search end to end with frames from the station and from the AP), UI layout 31 screens without
  errors, serial test tool vs. simulator 32 OK / 0 FAIL (new: station RSSI search), web flasher 37/37.
- FAP 0.3.0: 55 264 bytes, SHA-256 `649e87c087b5115b…`, built with SDK 1.5.1 / API 88.2 without warnings.

### Hardware tests
- 0.3.0: **none yet**. Flow: `docs/HARDWARE_TESTPLAN.md` §5 and §6.

## 0.2.0 – 2026-12-15

### Audit
- `docs/AUDIT_CLIENTS_UI.md`: state before 0.2.0, SDK evidence for receiving data frames, assignment rules,
  terms, limits (one channel, no ac/ax decoding assumed, random MACs), BLOCKED: “connected right now”,
  OUI names, stations with the original firmware (`STASCAN` is not used on purpose).

### Firmware (wrf/2, `proto` stays 2, new feature word `sta_scan`)
- `STA_START <bssid> <channel>` / `STA_STOP`, output `STAS:` (1/s), `STA2:` (changed stations), `STAS:END`;
  errors `ERR:STA_START:busy|radio`, `ERR:CMD:args`; ends after 60 s without a command.
- New `src/firmware/sta_track.c/.h`: assignment only from frame control and addresses, evidence `DRAUPL`,
  RSSI only from frames sent by the station, 32 entries, 300 s expiry, replacement from 60 s.
- `wifi_scan_ameba.cpp`: station mode in the existing promiscuous callback, copy under `rtw_enter_critical`.
- Version in one place, `config.h` (`WRF_FW_VERSION`); the build, flash and site scripts read it from there.
- Image `km0_km4_image2.bin` SHA-256 `fcf5ce6010df56c1…`; boot loaders unchanged.

### FAP 0.2.0
- Station overview: AP details → Right. List with assessment (filled = likely associated, half = join seen,
  empty = observed only, cross = leave seen), MAC, RSSI or `--`, age; filter; station details
  with 10 lines and legend. States: starting, running, no response, ended, rejected, table full.
- Disabled with firmware without `sta_scan` (0.1.0, original), with a hint.
- New UI: central constants (`ui.h`), renderers (`ui.c`), views (`views.c`), own menu,
  status bar with real values only, hint bar with key symbols, AP details as an intermediate step,
  dialogs (board busy, function not available), selection bound to BSSID/MAC.
- `application.fam`: `fap_version` 0.2, new sources. Build 51 804 bytes, SHA-256 `a0b8baa6c984a0cb…`.

### Web flasher and tools
- Page: “Stations” button per network (only with `sta_scan`), station table with assessment and evidence.
- Simulator (`?sim=1`) as firmware 0.2.0 with synthetic stations `02:53:49:4D:00:xx`.
- `tools/wrf_serial_test.py`: station test with field checks (`--sta-seconds`), skipped without `sta_scan`.
- `tools/ui_preview/`: read the fonts from the local ufbt SDK, render all views as PNG, edge check.
- `tools/test_webflasher.mjs`: version from `config.h`, check of the simulator station lines.

### Tests (all without hardware)
- FAP core 274/274, firmware + integration 440/440, UI layout 27 views without errors,
  test tool vs. simulator 28 OK / 0 FAIL, web flasher 32/32. Overview: `docs/TESTMATRIX.md`.

### Hardware tests
- 0.1.0: flashed and used according to the user (scan and RSSI search work), no logs.
- 0.2.0: **none yet**. Flow: `docs/HARDWARE_TESTPLAN.md` §5.

## 0.1.0 – 2026-12-15

### Phase 0 – audit
- Original repository `pingequalab/5ghost-wifi-lab` @ `b3f68d5` (v2.9.0) cloned to `legacy/5g`,
  unchanged (`git status` clean). Report: `docs/PHASE0_AUDIT.md`.

### Phases 1–3 – new FAP `wifi_rssi_finder`
- Own appid/name/data folder (`/ext/apps_data/wifi_rssi_finder/`); no code taken from the original FAP.
- UART client with expansion release, limited line length, clean close on every exit.
- Parser for `IDENT:`, `AP:` (robust against `|` in the SSID), `AP2:`, `SCAN:OK/ERR`, `RSSI:`, `ERR:`.
- AP table over several scans, keyed by BSSID; sorting RSSI/SSID/channel; channel map 2.4/5 GHz.
- RSSI search: target BSSID, median/mean (window 1–15), trend with hysteresis, peak hold,
  history graph, age of the last value, missing values never shown as 0 dBm, hint “not a distance”.
- State machine IDLE → PROBING → SCANNING → AP_LIST → TRACKING → STOPPING/ERROR;
  never two commands at once; timeouts; error state after 3 sweep timeouts.
- Optional CSV log, persistent settings, board info/debug view with raw lines.
- Build: SDK 1.5.1, API 88.2, APPCHK without blocked symbols.

### Phase 4 – firmware prototype (core)
- Protocol wrf/2 (`docs/PROTOCOL.md`), command parser, answer formats, state machine, mock backend.
- Ameba radio backend (`wifi_scan_ameba.cpp`): passive reception via `wifi_set_promisc(RTW_PROMISC_ENABLE_2)`
  and `wifi_set_channel`, 38 channels at 280 ms each; RSSI tracking from frames of the target. No transmit
  functions, no change of transmit power or region. Every SDK call with its source in `docs/FIRMWARE.md`.
- Beacon/probe response parser (`beacon_parse.c`): SSID, channel (DS/HT), RSN/WPA/WEP, PMF.
- Sketch `firmware.ino`: listens on `Serial` (USB/LOG) and `Serial1` (PB1/PB2), answers on the input port.
- Build with arduino-cli 1.6.0 + `realtek:AmebaD@3.1.7`, board `Ai-Thinker_BW16`: 684 796 bytes,
  reproducible (two builds bit-identical).

### Flash and test preparation
- Firmware: switch the radio on at start, boot message on USB; channels refused by the driver are
  skipped (before: wrong channel assignment possible); diagnosis line after every sweep.
- `tools/flash_firmware.ps1`: recovery proof for the 5Ghost, hash check of all three images, range check,
  `EraseFlash=Disable` enforced, dry run, confirmation `FLASH`. Safety checks tested without a board.
- `tools/wrf_serial_test.py`: automatic USB test (IDENT, CAPS, PING, error paths, scan, abort, RSSI stream),
  monitor mode, log file; with the original firmware only `HELLO`/`LISTAP`/`STOP`.
- Host simulator `build/wrf_sim.exe`; `docs/FLASH_AND_TEST.md`.

### Web flasher (GitHub Pages)
- `site/`: connect the board via Web Serial (COM port picker in the browser), flash the firmware, test over USB
  (identify, scan, RSSI tracking), download the FAP and the firmware; simulator mode `?sim=1`.
- Download protocol after Realtek's published source (`upload_image_tool.cpp`), 115200 baud throughout;
  only the three image regions are erased/written, checksum check afterwards, checksum of the last
  sector (UID) before/after; aborts before any erase if this query fails.
- `tools/test_webflasher.mjs`: 27 checks against the protocol simulator (among them: no byte outside the
  three regions changed, error cases). Workflow `.github/workflows/pages.yml`: tests, then publishing.
- `THIRD_PARTY_NOTICES.md`; `tools/build_firmware.ps1` downloads arduino-cli 1.6.0 itself if needed (SHA-256 checked).

### Tests
- Host: 158 (FAP core) + 304 (firmware, beacon parser, integration) checks green;
  test tool vs. simulator 22 OK / 0 FAIL.

### Hardware tests
- none at that time (see `docs/HARDWARE_TESTPLAN.md`).
