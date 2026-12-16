# User interface of the FAP (since 0.2.0)

![All views with mock data](img/ui_preview_mock.png)

*Image: output of the host renderer with **invented mock data** (SSIDs “Demo-…”, stations
`02:53:49:4D:…`). Shows the layout only, no real measurements.*

## Structure

| File | Task |
|---|---|
| `src/fap/ui.h` | all layout constants (128×64, margins, row heights, baselines) and the renderer interface |
| `src/fap/ui.c` | reusable renderers, without any knowledge of WiFi |
| `src/fap/views.c/.h` | one function per view; reads session and UI state, never sends |
| `src/fap/beep.c/.h` | RSSI → tone mapping of the search beep |
| `src/fap/wifi_rssi_finder.c` | input, view changes, UART, timer, beep thread |
| `src/fap/tests/host_canvas.c` | canvas replica for the PC (u8g2 decoder) |
| `src/fap/tests/ui_preview.c` | renders every view with mock data, checks the edges |

## Constants (`ui.h`)

| Name | Value | Meaning |
|---|---|---|
| `UI_W`, `UI_H` | 128, 64 | display |
| `UI_MARGIN` | 2 | left/right margin |
| `UI_STATUS_H` | 10 | status bar (inverted), baseline 8 |
| `UI_TOP` | 11 | first content row |
| `UI_ROW_H` | 10 | list row, baseline +8 |
| `UI_LIST_ROWS` | 4 | visible list rows |
| `UI_HINT_LINE`, `UI_HINT_BL` | 53, 62 | hint bar at the bottom |
| `UI_SCROLL_W` | 3 | scroll bar |
| `UI_ELLIPSIS` | `..` | truncation mark |

## Renderers (`ui.c`)

`ui_status_bar` · `ui_status_activity` (three dots, only while something runs) · `ui_hint_bar`
(OK/Back/arrow symbols + text) · `ui_list_row`, `ui_row` (selection as a rounded frame) ·
`ui_mark` (filled/half/empty/cross) · `ui_scrollbar` · `ui_list_scroll` · `ui_signal_bars`
(old = dotted) · `ui_meter` (−100…−30 dBm with a peak mark) · `ui_detail_row` · `ui_message` ·
`ui_dialog` · `ui_tag` (inverted label, e.g. “OLD”, “FULL”) · `ui_fit` (truncation by pixel width).

## Rules

1. **Built-in fonts only**, ASCII only.
2. **Status bar:** title on the left, only real values on the right (board identity, counters, channel, dBm).
   No clock, no battery, no placeholders.
3. **Truncation:** text that does not fit is cut with `..` by pixel width; the right column wins over the
   left one (values stay complete, names are cut).
4. **Selection:** bound to BSSID/MAC. New scans, a new sort order and new stations do not move the cursor.
5. **Old values:** RSSI older than 3 s (AP search), 8 s (station search) or 10 s (station list) → “OLD”, `--`
   or dotted bars. The beep pauses at the same limits. Missing values are never shown as 0 dBm.
6. **Mock data** exists only in the host renderer; the app itself never shows invented values.
7. **Backlight:** while the app is open the display is kept lit (`sequence_display_backlight_enforce_on`);
   on exit it is handed back to the system setting. So searching by ear does not time out the screen.
8. **Channel map:** the quietest channel is underlined and named in the status bar (“quiet N”). 2.4 GHz
   weighs overlapping neighbours of 1/6/11; 5 GHz takes the seen channel with the fewest APs.

## Keys per view

| View | Up/Down | Left/Right | OK | Back |
|---|---|---|---|---|
| Menu | select | – | open | exit the app |
| Scan | – | – | again (after an error) | cancel (`STOP`) |
| Networks | select | sort signal/A-Z/channel | AP details | menu |
| AP details | – | Right: stations | RSSI search | networks |
| RSSI search (AP or station) | value ↔ history | beep on/off | reset the peak | AP details (`RSSI_STOP`/`STOP`) or, for a station, station details with the overview running again |
| Stations | select | filter all ↔ associated | station details | AP details (`STA_STOP`) |
| Station details | scroll | Right: legend of the evidence | RSSI search for this station | stations |
| Channels | – | 2.4 ↔ 5 GHz | – | menu |
| Dialog | – | – | close | close |

## Search beep

- Tone from `beep_tone_for_rssi()` on the smoothed value: 440 Hz / every 1200 ms at −95 dBm and weaker,
  1960 Hz / every 90 ms at −35 dBm and stronger, 13 steps with linear interpolation, tone length 30–60 ms.
- A separate thread (`WrfBeep`) checks every 10 ms whether the search screen is open, the session is tracking, the
  beep is on and the value is fresh (3 s AP, 8 s station); it plays the tone through the notification service
  (`notification_message_block`), so the Flipper's volume setting applies. A rising level shortens the pause at once.
- On/off: Left/Right on the search screen or Settings → “Search beep”; saved as `sound=` in the settings file.

## Building the preview

`sh tools/run_tests.sh` builds the preview automatically when a ufbt SDK is installed
(`~/.ufbt/current/lib/libu8g2.a`). The fonts are read from the SDK and **not** stored in the
repository. Result: `build/ui_png/*.png` and `build/ui_png/_overview.png`.
The test fails when a view draws outside 128×64.
