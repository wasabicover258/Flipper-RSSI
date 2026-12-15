# Audit: station detection, station search and user interface (versions 0.2.0 and 0.3.0)

State 2026-12-15. This document separates **documented**, **assumption** and **BLOCKED**.
SDK evidence is given relative to `packages/realtek/hardware/AmebaD/3.1.7/`.

## 1. Starting point (version 0.1.0)

| Area | State before 0.2.0 |
|---|---|
| FAP | AP scan 2.4 + 5 GHz, channel map, RSSI search for one BSSID, CSV, settings. UI from system modules (submenu, text box, variable item list) plus own drawing functions per view. |
| Firmware | wrf/2 with `LISTAP`, `RSSI_START/STOP`, `PING`, `CAPS`, `STOP`. Reception via promiscuous mode only, no transmit functions. |
| Stations (clients) | **not present**, neither in the FAP nor in the own firmware. |
| Hardware | Flashed with the web flasher according to the user's feedback; scan and RSSI search “work very well”. **User report, no logs**, therefore listed as “hardware (user report)” in the test matrix. |

## 2. Part 1 – passive station detection

### 2.1 Technical evidence

| Question | Result | Evidence |
|---|---|---|
| Does the driver deliver data and management frames of other devices? | yes, mode “all 802.11 packets” | `RTW_PROMISC_ENABLE_2 = 3 /**< Fetch all 802.11 packets*/` – `system/component/common/drivers/wlan/realtek/include/wifi_constants.h:553` |
| Which fields are available in the callback? | raw frame from frame control; extra info with `rssi` | `ieee80211_frame_info_t` (`i_fc`, `i_addr1..3`, `bssid`, `encrypt`, `rssi`) – `…/include/wifi_structures.h:211-224` |
| How does Realtek itself read addresses and To/From DS? | `buf+4` = address 1, `buf+10` = address 2, type from `*buf`, DS bits from `i_fc` | example `promisc_callback_all` – `system/component/common/api/wifi/wifi_promisc.c:388-433` |
| Is `millis()` allowed in the callback? | yes, it only reads a counter | `cores/ambd/wiring.c:76` |
| Has anybody done this on this chip already? | yes: the original 5Ghost firmware, command `STASCAN`; its CHANGELOG reports data and management frames received on the device | `legacy/5g` @ `b3f68d5` (local only, see README) |

**Assessment:** feasible, **not BLOCKED**. Implemented in 0.2.0 and host tested,
**not tested on hardware**.

### 2.2 Why not the original command `STASCAN`?

The original firmware answers `STASCAN <bssid> <channel> 8` with `STA:<idx>|<mac>|<rssi>|<frames>`.
How it assigns a station to an AP is only in the closed firmware code. Without evidence of the
assignment rule the app could not honestly say what an entry means. Therefore:

- The FAP **never** sends `STASCAN`. `STA:` lines are counted as unknown and ignored.
- With the original firmware the station overview is **disabled** (hint in AP details: “needs FW 0.2”).
- Own commands `STA_START`/`STA_STOP` with documented rules (`PROTOCOL.md`).

### 2.3 Assignment rules (header fields only)

Only frame control, addresses 1–3 and the driver's RSSI value are evaluated.
Payload is neither read nor stored. `B` = BSSID of the chosen AP.

| Frame | Condition | Station | Evidence | RSSI taken? |
|---|---|---|---|---|
| data, ToDS=1, FromDS=0 | addr1 = B | addr2 | `D` data to AP | yes (station sends) |
| data, ToDS=0, FromDS=1 | addr2 = B | addr1 | `R` data from AP | no (AP sends) |
| management subtype 0–3 (assoc/reassoc) | addr3 = B | peer of B | `A` | only if the station sends |
| management subtype 11 (auth) | addr3 = B | peer of B | `U` | only if the station sends |
| management subtype 4/5 (probe req/resp) | addr3 = B | peer of B | `P` | only if the station sends |
| management subtype 10/12 (disassoc/deauth) | addr3 = B | peer of B | `L` | only if the station sends |

Ignored: WDS (ToDS=FromDS=1), ad hoc (ToDS=FromDS=0 for data), control frames, group addresses,
null address, the BSSID itself, frames shorter than 24 bytes, protocol version ≠ 0.
Code: `src/firmware/sta_track.c`, tests: `src/firmware/tests/test_firmware.c` (`test_sta_track`).

### 2.4 Terms in the app

| Evidence | Shown as | Meaning |
|---|---|---|
| last `L` | “leave seen” | disassociation or deauthentication with this AP seen |
| `D` or `R` | “likely associated” | data traffic with exactly this BSSID seen |
| `A` or `U` | “join seen” | a join attempt seen, no data yet |
| `P` only | “observed only” | only probe traffic, no assignment |

“Connected right now” is **never** shown. Every detail view says “Link: unknown (passive)”.
“Last seen” is always given with its age. RSSI appears only when a frame **of the station itself**
gave a value; older than 10 s → marked “old”, or `--` in the list.

### 2.5 Limits (assumptions and known gaps)

1. **One channel only:** reception happens only on the AP's channel. Stations on other channels
   (roaming, band steering) are missing. For 40/80 MHz networks only the primary channel is set.
2. **Modulation (assumption):** according to the vendor the RTL8720DN is an 802.11a/b/g/n chip. Frames sent only
   at 802.11ac/ax rates (VHT/HE) can probably not be decoded. Modern devices may therefore appear only through
   management frames (basic rates) or not at all. **Not measured.**
3. **2.4 GHz uplink:** the original project reports that the chip did not hear certain uplink frames from clients
   on 2.4 GHz. The consequence would be: stations appear only with `R` (from the AP), without RSSI.
4. **Random MACs:** many devices use locally administered addresses (bit 1 in the first byte). The app
   marks them as “random/local”. One device can appear several times.
5. **Sleeping/quiet devices** send rarely. No list is complete; the app says so in the empty state.
6. **Tables:** firmware 32 entries, max. age 300 s; when the table is full, the oldest entry is
   replaced if it was not seen for ≥ 60 s, otherwise the new one is dropped and counted (`full_drops`, shown as “FULL”).
7. **Times** are relative (“12s ago”). Neither the board nor the app has a reliable clock for them.

### 2.6 BLOCKED

| Function | Reason | Missing evidence |
|---|---|---|
| status “connected right now” | cannot be told passively with certainty | the AP's association table (only with access to the AP itself) |
| vendor name from OUI | license of the OUI database for redistribution unclear | a clarified license of an OUI list |
| station detection with the original firmware | assignment rule of `STASCAN` unknown | source code or documentation of the original firmware |

### 2.7 Safety frame

Receive only. The firmware has no function that transmits frames and changes neither transmit power nor region.
No deauth, no handshake or PMKID capture, no payload. Station data lives only in RAM; the station list is not
written to the SD card. The CSV log of the RSSI search stores time, target address, channel and RSSI only.

## 3. Part 2 – user interface (0.2.0)

| Requirement | Implementation |
|---|---|
| amber/orange, monochrome | The Flipper Zero has a monochrome LCD with orange backlight; the app draws black on light. The preview PNGs (`tools/ui_preview`) imitate that. |
| built-in fonts only | `FontPrimary`, `FontSecondary`, `FontBigNumbers` (`canvas_set_font`). No own fonts, ASCII only. |
| status bar with real data only | title + board identity (`WRF 0.2.0`, `probing`, `no IDENT`, `USART busy`) or real counters. No clock, no battery: both left out on purpose instead of placeholders. |
| central constants, reusable renderers | `src/fap/ui.h` (constants), `src/fap/ui.c` (status bar, list row, signal bars, detail row, dialog, hint bar, scroll bar, meter) |
| drawing separate from logic | `src/fap/views.c` only reads session and UI state, never sends anything. Input and UART in `wifi_rssi_finder.c`. |
| controlled truncation, stable selection | `ui_fit()` cuts with “..” by pixel width. The selection is bound to the BSSID or MAC, not to the row number. |
| views | menu, scan, networks, AP details, RSSI search (+ history), stations, station details, channels, dialogs |

Details: `docs/UI.md`.

## 4. Part 3 – RSSI search for a station and search beep (0.3.0)

### 4.1 Station search – evidence

| Question | Result | Evidence |
|---|---|---|
| Can the existing firmware measure a station's RSSI? | yes, without change | the RSSI search compares the **transmitter address** (address 2) of every received frame with the target (`wrf_frame_ta` in `src/firmware/beacon_parse.c`, used in the promiscuous callback of `wifi_scan_ameba.cpp`). A station is the transmitter of its own data/management frames. |
| Does `RSSI_START` accept a station MAC? | yes | the command parser accepts any unicast or group MAC (`uart_protocol.c`); only `STA_START` refuses group addresses. |
| Are frames sent *to* the station counted wrongly? | no | there the station is address 1, the AP is address 2. Host test: `test_integration_stations` injects both kinds; only the station's frames change the value. |
| Which channel? | the AP's channel from the running station overview (`STAS:` line) | `session_track_station` in `src/fap/session.c` |

Limits: the same as in §2.5 apply. In addition, a station gives values **only while it transmits**: a phone with a
dark screen may send a few frames per minute, a streaming phone many per second. The app therefore keeps a station
value usable for 8 s (AP: 3 s) and otherwise shows “OLD” and pauses the beep. If a station is only seen with `R`
(no own frames heard, §2.5 point 3), the search gets no values. **Not measured on hardware.**

### 4.2 Search beep

| Requirement | Implementation |
|---|---|
| faster and higher the closer you are | `beep_tone_for_rssi()`: −95 dBm → 440 Hz every 1.2 s, −35 dBm → 1960 Hz every 90 ms, 13 steps, linear in between; the smoothed value is used, so single outliers do not jump. |
| approaching vs. moving away audible | every 2 dB change changes the pitch (host test). Higher = stronger = usually closer, but RSSI is not a distance (walls, body, antenna position). |
| respects the user | through the notification service (volume setting of the Flipper), switchable on the search screen (Left/Right) and in the settings, silent outside the search screen and without a fresh value. |
| no API guess | `notification_message_block`, `NotificationMessageTypeSoundOn/Delay/SoundOff`, `furi_thread_*` checked in the SDK's `api_symbols.csv` and `notification.h` (SDK 1.5.1, API 88.2). |

Not checked on hardware: loudness, whether the tone is clean at 90 ms intervals, behaviour in silent mode.
