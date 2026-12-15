# Flipper RSSI – WiFi RSSI Finder for Flipper Zero + 5Ghost / BW16

Independent software for the PINGEQUA 5Ghost (BW16 / RTL8720DN) on the Flipper Zero:
passive dual-band AP overview, channel map, an RSSI search aid for **one** chosen AP or station with a beep
that gets higher and faster as the level rises, and a passive overview of the stations that talk to one AP.
Not affiliated with PINGEQUA. The original app and the original board firmware stay untouched.

> RSSI is not a distance measurement. The app only shows a relative trend.
> Use it only in your own environment or where you have explicit permission.

## Web flasher

**https://wasabicover258.github.io/Flipper-RSSI/** – connect the board via USB, choose the COM port in the browser,
flash the firmware, test it, download the Flipper app. Needs Chrome or Edge on a desktop computer (Web Serial).
Try it without a board: [`?sim=1`](https://wasabicover258.github.io/Flipper-RSSI/?sim=1).

> Firmware 0.1.0 runs on the 5Ghost board according to user feedback. **Firmware 0.2.0 (station overview) and
> app 0.3.0 (beep, station search) are not tested on hardware yet.** Try the way back with the
> [official 5Ghost flasher](https://flash.pingequa.com/devices/bw16-5ghost) first
> (see [docs/FLASH_AND_TEST.md](docs/FLASH_AND_TEST.md)).
>
> App 0.3.0 needs **no new firmware**: the station search uses the existing `RSSI_START` command of firmware 0.2.0.

## Layout

```
legacy/5g/            original repository v2.9.0, local only, for the audit (not in this repository, see below)
src/fap/              Flipper app (appid wifi_rssi_finder)
  wifi_rssi_finder.c    app: input, view changes, beep thread, lifecycle
  views.c/.h            all screens (drawing only)
  ui.c/.h               layout constants and renderers (status bar, list, dialog …)
  beep.c/.h             RSSI -> tone mapping for the search beep     (platform independent)
  sta_table.c/.h        station table, assessment                    (platform independent)
  uart_client.c/.h      USART, expansion, line reception
  protocol.c/.h         parser compat + wrf/2                        (platform independent)
  session.c/.h          state machine                                (platform independent)
  ap_table.c/.h         AP table, channel map                        (platform independent)
  rssi_filter.c/.h      median/mean, trend, peak                     (platform independent)
  storage.c/.h          settings, CSV
  tests/                host tests, host canvas and UI preview
src/firmware/         own BW16 firmware (wrf/2)
docs/                 audit, protocol, build, test plan, recovery, firmware status
tools/run_tests.sh    all host tests
tools/build_firmware.ps1  build the firmware (no upload)
tools/flash_firmware.ps1  flash the firmware (with checks and confirmation)
tools/wrf_serial_test.py  test the firmware over USB (without Flipper)
tools/test_webflasher.mjs  test the web flasher against the protocol simulator (Node)
tools/make_site.py    copy the release files into the site
tools/ui_preview/     read the fonts from the SDK, render the preview as PNG
site/                 web flasher (GitHub Pages)
dist/                 built FAP and firmware images
```

## Quick start

```powershell
sh tools/run_tests.sh                       # host tests
node tools/test_webflasher.mjs              # web flasher against the simulator
cd src\fap; python -m ufbt                  # build the FAP (SDK 1.5.1 / API 88.2)
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1   # build the firmware, no upload
```
Details: [docs/BUILD.md](docs/BUILD.md). Before installing: [docs/HARDWARE_TESTPLAN.md](docs/HARDWARE_TESTPLAN.md).

For the line references in the audit, clone the original repository locally (it is not versioned here):
```powershell
git -c core.longpaths=true clone https://github.com/pingequalab/5ghost-wifi-lab legacy/5g
```
```powershell
git -C legacy/5g checkout b3f68d5dd470f2ae4319bf521c25e214bce759d9
```

## Using the RSSI search

- **AP:** Networks / Search → choose an AP → OK (details) → OK (Search).
- **Station:** Networks / Search → AP → OK (details) → Right (stations) → choose a station → OK (details) → OK (Search).
  Back returns to the station overview of the same AP; the table is kept.
- On the search screen: OK resets the peak, Up/Down shows the history, **Left/Right switches the beep on or off**
  (also in Settings → “Search beep”). The beep follows the Flipper's own volume setting.
- The beep goes from 440 Hz every 1.2 s (−95 dBm and weaker) to 1960 Hz every 90 ms (−35 dBm and stronger).
  Every 2 dB change is audible. It stops when there is no usable value: AP older than 3 s, station older than 8 s.
- A station only gives values while it transmits. A phone with a dark screen may send only every few seconds;
  in that case the screen shows “OLD” and the beep pauses.

## Feature status

| Feature | Status |
|---|---|
| Passive AP scan 2.4 + 5 GHz (SSID, BSSID, channel, RSSI, security, PMF) | implemented (compat: original `LISTAP`) |
| Merging over several scans | implemented |
| Channel map | implemented |
| Firmware info (version, protocol, caps) | implemented |
| RSSI search for an AP (smoothing, trend, peak, history, age) | implemented |
| RSSI search fast mode (~2 values/s) | FAP + own firmware; 0.1.0 tested on hardware by the user |
| CSV log, settings | implemented |
| Passive station overview for one AP (MAC, evidence, RSSI, first/last seen, frames) | since 0.2.0, FAP + own firmware, host tested, **not tested on hardware**; disabled with the original firmware |
| **RSSI search for a station, with beep** | **new in 0.3.0**, FAP only (uses `RSSI_START` of firmware ≥ 0.1.0 with the station's MAC), host and simulator tested, **not tested on hardware** |
| **Search beep (higher and faster when closer)** | **new in 0.3.0**, mapping host tested, sound **not tested on hardware** |
| Status “connected right now” | **BLOCKED** – cannot be told passively (`docs/AUDIT_CLIENTS_UI.md`) |
| UI: status bar, hint bar, dialogs, station details | since 0.2.0 (`docs/UI.md`), layout checked in the host renderer |
| English texts everywhere (app, web page, tools, docs) | **new in 0.3.0** |
| BLE overview | not available (format exists, for later) |
| OUI vendor names | not available (data license unclear) |
| Setting the region, RGB LED | not taken over / excluded on purpose |
| Deauth, beacon spam, evil portal, handshake/PMKID, GATT probe, BLE spoofing | **excluded on purpose** |

## Documents

- [Phase 0 audit](docs/PHASE0_AUDIT.md) – license, documented UART commands, feature matrix, open questions
- [Audit stations + UI (0.2.0)](docs/AUDIT_CLIENTS_UI.md) · [UI](docs/UI.md) · [Test matrix](docs/TESTMATRIX.md)
- **[Flashing and testing – step by step](docs/FLASH_AND_TEST.md)**
- [Protocol](docs/PROTOCOL.md) · [Firmware status](docs/FIRMWARE.md) · [Recovery](docs/RECOVERY.md)
- [Changelog](CHANGELOG.md)

## License

MIT for all own code (`LICENSE`). Third-party parts of the firmware binaries and of the
web flasher: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
