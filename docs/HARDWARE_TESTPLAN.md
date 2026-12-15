# Hardware test plan

Test only in your own environment or where you have explicit permission. The new FAP sends only
`HELLO`, `LISTAP`, `STOP` (plus `RSSI_START`/`RSSI_STOP`/`STA_START`/`STA_STOP`/`PING` with the own firmware) – all passive.
Overview of what has been tested and how: `TESTMATRIX.md`.

## 1. Record the starting state (before any installation)

- [ ] Write down the Flipper firmware and version (Settings → Info).
- [ ] Start the original app 2.9.0 → About: write down the board firmware version.
- [ ] Save the original FAP file + `SHA256SUMS.txt` from release v2.9.0 locally.
- [ ] Take a photo of the board revision / print.

## 2. Installing the new FAP

- [ ] Install `wifi_rssi_finder.fap`; the original app stays in the menu and still starts normally.
- [ ] Start the new app **without** a board: the menu appears, “Scan WiFi” → timeout error after ≤ 25 s, no hang.
- [ ] Board info shows “no IDENT answer”.
- [ ] Back from every screen, exit the app, then start the original app → works (UART/expansion free again).

## 3. With the board (original firmware)

| # | Test case | Expectation |
|---|---|---|
| 3.1 | start | Board info: `brand=5GHOST`, `fw=…`, mode “compat (LISTAP)” |
| 3.2 | scan | AP list after ~11 s; 2.4 and 5 GHz entries |
| 3.3 | no AP in range (shielding / basement) | empty list, no crash |
| 3.4 | many APs (> 64) | 64 entries, Board info shows “dropped n” |
| 3.5 | mesh: same SSID, several BSSIDs | separate rows |
| 3.6 | own test AP with SSID `a|b` and `Café` | shown as `a|b` or `Caf??`; write down the debug raw line (open question 1) |
| 3.7 | own hidden network | `<hidden>` |
| 3.8 | search for your own AP | value about every 11 s, “Ns ago” counts up, trend/peak react to movement; beep only while the value is ≤ 3 s old (so mostly short bursts in compat mode) |
| 3.9 | switch off your own AP during the search | the “not seen” count rises, the value does **not** jump to 0 dBm, the beep stops |
| 3.10 | Back during a running sweep | the list shows activity dots, usable afterwards; no double LISTAP (debug log) |
| 3.11 | unplug the board during the search | error message after 3 timeouts, Back works |
| 3.12 | CSV log on, search for 2 min | file under `/ext/apps_data/wifi_rssi_finder/track_*.csv`, missing values as empty fields |
| 3.13 | change settings, restart the app | values are kept (`settings.txt`) |
| 3.14 | start/exit the app several times | the original app still works afterwards |
| 3.15 | answer to `STOP` during a sweep | write down the debug log (open question 3) |

## 4. Own firmware (flow: `FLASH_AND_TEST.md`)

- [ ] Recovery proof recorded in `RECOVERY.md`; separate BW16 board first, if available
- [ ] `python tools/wrf_serial_test.py --port COMx` → 0 FAIL, keep the log
- [ ] over USB (`Serial`, 115200) in a serial monitor: `HELLO` → `IDENT:brand=WRF…`, `LISTAP` gives `AP2:` lines
      with realistic SSIDs/channels/RSSI on 2.4 **and** 5 GHz, ending with `SCAN:OK` after ~11 s
- [ ] `RSSI_START <bssid> <channel>` on your own AP: values change when moving away/closer
- [ ] check the wiring Flipper 13/14 ↔ BW16 PB1/PB2 (`Serial1`) and write it down here
- [ ] IDENT shows `brand=WRF;proto=2`, Board info “fast (RSSI_START)”
- [ ] the search gives ~2 values/s; Back sends `RSSI_STOP`, the board answers `RSSI:END`
- [ ] exit the app without Back (e.g. restart the Flipper) → the board ends the stream by itself after ≤ 60 s
- [ ] unknown firmware version (e.g. `proto=3`) → the app stays usable

## 5. Station overview and UI (firmware 0.2.0, FAP 0.3.0)

Before: connect your own phone to your own WiFi and play a video (creates data traffic).

| # | Test case | Expectation |
|---|---|---|
| 5.1 | Board info | `Station scan: available` |
| 5.2 | Networks → own network → OK | AP details: BSSID, channel, security, “Stations: not scanned” |
| 5.3 | Right (stations) | “starting, channel n”, after ≤ 2 s “Ch n \| 1s \| … fr” |
| 5.4 | phone is streaming | the phone's MAC (usually random) appears as “likely associated” (filled dot), an RSSI value, “0s” |
| 5.5 | phone closer/further away | the RSSI of the phone's row changes |
| 5.6 | switch off the phone's WiFi | maybe “leave seen” (cross); RSSI `--` after 10 s; the entry disappears after 5 min |
| 5.7 | switch the phone's WiFi on again | “join seen” (half dot), then “likely associated” |
| 5.8 | OK on a station, Up/Down | 10 detail rows, “Link: unknown (passive)”; Right = legend |
| 5.9 | Left/Right in the list | filter “associated only” ↔ all, the selection stays on the same MAC |
| 5.10 | unplug the board during the station overview | after ≤ 4 s “NO RESPONSE”, Back works |
| 5.11 | Back from stations | the board reports `STAS:END` (debug raw lines), RSSI search still possible afterwards |
| 5.12 | one 2.4 GHz and one 5 GHz network | write down whether stations with `D` (uplink) appear or only with `R` |
| 5.13 | FAP 0.3.0 with the original firmware | AP details “needs FW 0.2”, Right shows no station mode; scan and search as before |
| 5.14 | regression: RSSI search on your own router | as 4.x: ~2 values/s, trend/peak, Back sends `RSSI_STOP` |
| 5.15 | readability | all views without cut characters; long SSIDs end with `..` |

## 6. Station search and beep (firmware 0.2.0, FAP 0.3.0)

Before: phone on your own WiFi, video playing. Flipper volume (Settings → Sound) not muted.

| # | Test case | Expectation |
|---|---|---|
| 6.1 | AP search on your own router, walk towards it | beep gets higher and faster; walking away: lower and slower |
| 6.2 | Left/Right on the search screen | “Sound off” / “Sound on” in the hint bar, beep stops/starts; setting kept after restart |
| 6.3 | Flipper volume to 0 / silent mode | no beep (notification service respects the setting); write down what happens |
| 6.4 | stations → phone → OK → OK (Search) | title “STA xx:xx:xx”, the phone's MAC at the bottom, values while the phone streams, beep |
| 6.5 | carry the phone away / hide it, or bring the Flipper closer | the value and the beep follow the distance trend |
| 6.6 | pause the video, dark screen | values get rare; after 8 s “OLD” and the beep pauses; write down how often the phone still sends |
| 6.7 | Back from the station search | station details again, the overview keeps running (activity dots, same table) |
| 6.8 | a station with `R` only (no RSSI in the list) | OK still starts a search; expect “waiting”/no values – write down |
| 6.9 | CSV log on during a station search | file contains the station MAC in the `target` column |
| 6.10 | station search for 2 min without input | the stream keeps running (PING every few seconds), no `RSSI:END` |

Record results with date, firmware versions and anything unusual in `CHANGELOG.md` under “Hardware tests”.
