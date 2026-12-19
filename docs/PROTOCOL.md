# UART protocol reference

Three dialects. The FAP detects automatically which one is present from the `IDENT:` answer.

| | **compat** (old 5Ghost firmware) | **official/radar** (5Ghost firmware ≥ 3.0.0) | **wrf/2** (own firmware, `src/firmware`) |
|---|---|---|---|
| Source | documented from the original FAP source, `PHASE0_AUDIT.md` §5 | read from the official FAP source (MIT), see below | defined in this document |
| Detection | `IDENT:` `proto=1`, single-letter `caps`, no `feat` | as compat **and** `caps` contains `R` (Signal Radar) | `IDENT:` `proto=2` and `feat=…rssi_track…` |
| AP lines | `AP:` (SSID **without** escaping) | `AP:` (same) | `AP2:` (SSID percent-encoded) |
| RSSI search | repeated `LISTAP` sweeps (~1 value / 11 s) | streaming `RADAR W <mac> <ch>` (~10 / s) | streaming `RSSI_START` (2 / s) |
| Stations | not used on old firmware | one-shot `STASCAN <bssid> <ch> 8` → `STA:` list | `STA_START` (from FW 0.2.0, `feat=…sta_scan`) |
| Station search | not available | `RADAR S <station MAC> <AP channel>` | `RSSI_START <station MAC> <AP channel>` |

> **official/radar** lets the **unmodified** PINGEQUA firmware serve both the original 5Ghost app and this one.
> The command/answer formats below are read from the official FAP's public source (`fap/signal_radar.c`,
> `fap/ghost5.c`, `fap/plugins/wifi/wifi_plugin.c` in `pingequalab/5ghost-wifi-lab`); the board firmware itself is
> closed/GPLv3-upstream and is not rebuilt or redistributed. The FAP only ever *reads* (`HELLO`, `LISTAP`, `RADAR`,
> `STASCAN`, `STOP`); it never sends `REGION`, `RGB*`, `DEAUTH*`, `PORTAL`, `BEACONSPAM`, `CAPTURE`, `PMKID` or any
> other active command of the official firmware.

## Physical layer (applies to both)

- Flipper: USART1 on the GPIO header (pin 13 TX, pin 14 RX), 115200 baud 8N1.
  Documented: original `uart_helper.c` line 170. Board side pins: **not documented** (open question).
  The BW16 has two UARTs: `Serial` = PA7/PA8 (LOG, on the USB CH340) and `Serial1` = PB1 TX / PB2 RX
  (`variant.h` lines 114–119). Assumption after delfyRTL: Flipper on `Serial1`. The own firmware therefore
  serves both and answers on the port the command came from.
- Line end `\n`; a preceding `\r` is tolerated.
- Max. line length board → Flipper: 256 bytes. The FAP drops longer lines completely.
- Max. command line Flipper → board: 96 bytes (the AmebaD RX ring is only 128 bytes, original CHANGELOG 2.7.4).
- Always only **one** running command: the FAP sends no new scan while a sweep runs.

## Commands (Flipper → board)

| Command | compat | wrf/2 | Answer |
|---|---|---|---|
| `HELLO` | ✓ documented | ✓ | `IDENT:k=v;k=v…` |
| `LISTAP` | ✓ documented | ✓ | n × `AP:`/`AP2:`, then `SCAN:OK` or `SCAN:ERR…` |
| `LISTAP 3` | ✓ documented (FW ≥ 2.8.0) | ✓ (1–3) | as above, results over 3 rounds |
| `STOP` | ✓ documented | ✓ | none; ends scan/tracking |
| `RSSI_START <MAC> <channel>` | – (`ERR:UNKNOWN`) | ✓ | `RSSI:` lines every 500 ms |
| `RSSI_STOP` | – | ✓ | `RSSI:END` |
| `PING` | – | ✓ | `PONG` (also keeps an RSSI stream alive) |
| `CAPS` | – | ✓ | `CAPS:listap,rssi_track,sta_scan` |
| `STA_START <BSSID> <channel>` | – | ✓ from 0.2.0 | `STAS:` once per second, then `STA2:` for changed stations |
| `STA_STOP` | – | ✓ from 0.2.0 | `STAS:END` (only when active, otherwise no answer) |
| `RADAR <W\|S> <mac12> <channel>` | official FW cap `R` | – | `RADAR:` lines (~10 / s) until `STOP` |
| `STASCAN <bssid12> <channel> 8` | official FW cap `R` | – | n × `STA:`, then `STA:OK` (`STAT:` diagnostics ignored) |

`RADAR`/`STASCAN` are the official 5Ghost firmware's own commands (used by its Signal Radar and client-list
features), read from the public FAP source. The MAC/BSSID is written **without** colons (12 hex). The FAP sends
**only** read-only commands (`HELLO`, `LISTAP`, `RADAR`, `STASCAN`, `STOP`; plus `RSSI_*`, `STA_*`, `PING`, `CAPS`
for the own firmware). `REGION`, `RGB*` and all active/disturbing commands of the original firmware are never sent.

### `RSSI_START` target

The firmware tunes to `<channel>` and, for each received frame of at least 16 bytes, compares the
transmitter address (address 2, bytes 10–15) with `<MAC>`. It reports the mean RSSI of the matching frames of each
500 ms period. The MAC can be an AP's BSSID (beacons, data from the AP) or a station's MAC (data, management and
control frames sent by the station). Frames sent *to* the station do not count. This behaviour exists unchanged
since firmware 0.1.0; FAP 0.3.0 is the first app version that uses it for stations.
A station only produces values while it transmits; quiet periods give `-`.

## Answers (board → Flipper)

### `IDENT:`
```
IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP;board=A1;auth=U;uid=A1B2C3D4   (original, example from a comment in ghost5.c line 9518)
IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,rssi_track,sta_scan                     (own firmware)
```
Unknown keys are ignored, values cut to the buffer size. The FAP uses `brand`, `fw`,
`proto`, `caps` (display only) and `feat`. No feature gating based on `auth`/`uid`.

### `AP:` (compat)
```
AP:<idx>|<ssid>|<bssid>|<channel>|<security>|<rssi>|<pmf>
AP:<idx>|<ssid>|<bssid>|<channel>|<security>|<rssi>          (older firmware, pmf missing)
```
- `ssid`: empty = hidden network. Not escaped. The FAP reads `idx` from the left and the fixed fields
  from the right, so that a `|` in the SSID does not shift the other fields.
  Non-ASCII bytes are shown as `?`.
- `bssid`: `AA:BB:CC:DD:EE:FF` (also accepted without colons).
- `channel`: 1–196; > 14 = 5 GHz.
- `security`: Realtek bit mask (WEP 0x1, TKIP 0x2, AES 0x4, SHARED 0x8000, WPA 0x200000,
  WPA2 0x400000, WPA3 0x800000).
- `rssi`: dBm. Values outside −120…−1 count as **invalid** (never as 0 dBm).
- `pmf`: 0 off, 1 optional, 2 required; empty/missing = unknown.

### `AP2:` (wrf/2)
Same field layout. SSID bytes outside 0x20–0x7E as well as `|` and `%` are encoded as `%XX`
(max. 96 characters). Invalid `%` sequences make the line invalid.

### `RSSI:` (wrf/2)
```
RSSI:<mac>|<channel>|<rssi>|<board_ms>
RSSI:<mac>|<channel>|-|<board_ms>          (no frame in this period)
RSSI:END                                   (stream ended: RSSI_STOP, STOP or 60 s without a command)
```

### `RADAR:` (official firmware, cap `R`)
```
RADAR:<rssi>|<pkts>|<age_ms>
```
- The stream is for the **current** `RADAR` target; the line carries no MAC. `rssi` −127…0 dBm, `pkts` 0…65535
  frames counted in the period, `age_ms` 0…600000.
- A real measurement needs `pkts > 0` and a plausible level (−115…−1 dBm); otherwise the FAP treats it as
  "no value" (a quiet period reports e.g. `RADAR:0|0|<age>`), never as 0 dBm.
- The stream runs ~10 Hz until `STOP`. There is no `PING` keep-alive and no `RADAR:END` marker.

### `STA:` / `STA:OK` (official firmware, STASCAN)
```
STA:<idx>|<mac>|<rssi or ->|<frames>        one client of the selected BSSID (mac is 12 hex, no colons)
STAT:<text>                                 diagnostic line, ignored
STA:OK                                      the one-shot client list is complete
```
- `STASCAN` is a one-shot scan: the firmware returns the `STA:` rows once, then `STA:OK`. The FAP drops a row
  whose `mac` is a group address, maps each client into the station table (shown as "likely associated", since
  STASCAN attributes stations to the BSSID) and offers a `RADAR S` RSSI search per client.
- `ERR:STASCAN:<code>` (or `ERR:UNKNOWN` on firmware without the feature) marks the scan as rejected.

### `STAS:` / `STA2:` (wrf/2, feature `sta_scan`)

Passive station overview for **one** BSSID on **one** channel. Assignment rules:
`AUDIT_CLIENTS_UI.md` §2.3.
```
STAS:<bssid>|<channel>|<stations>|<frames_all>|<frames_bss>|<replaced>|<runtime_ms>
STA2:<mac>|<evidence>|<last>|<rssi>|<rssi_age_ms>|<frames>|<first_ago_ms>|<last_ago_ms>
STAS:END
```
- `STAS:` comes every second, even without stations. It is followed by `STA2:` lines only for entries
  that changed since the last report.
- `evidence`: letters in fixed order from `DRAUPL` (D data to AP, R data from AP, A (re)association,
  U authentication, P probe, L disassoc/deauth). `last` = letter of the last evidence, must occur in `evidence`.
- `rssi` and `rssi_age_ms` are both `-` when the station itself has not sent a frame with a value yet.
- `last_ago_ms` ≤ `first_ago_ms`, `frames` ≥ 1, `mac` never a group address.
- The FAP drops lines that break one of these rules and counts them (Board info “Malformed STA lines”).
  `STA2:` before the first matching `STAS:` line and `STAS:` for another BSSID are ignored.
- `STAS:END`: end by `STA_STOP`, by `RSSI_START`/`STA_START` (mode change) or 60 s without a command.
  `STOP` ends silently (without `STAS:END`).
- Firmware table: 32 entries, max. age 300 s; when full → the oldest entry unseen for ≥ 60 s is replaced,
  otherwise the new entry is dropped and counted in `replaced`.

Example:
```
> STA_START AA:BB:CC:DD:EE:02 149
< STAS:AA:BB:CC:DD:EE:02|149|2|812|341|0|12000
< STA2:12:22:33:44:55:66|DR|D|-58|300|120|11000|300
< STA2:02:53:49:4D:00:02|R|R|-|-|14|9000|1200
> RSSI_START 12:22:33:44:55:66 149          (station search from the FAP)
< STAS:END
< RSSI:12:22:33:44:55:66|149|-57|500
< RSSI:12:22:33:44:55:66|149|-|1000
> RSSI_STOP
< RSSI:END
> STA_START AA:BB:CC:DD:EE:02 149          (back to the overview)
```

### Errors
```
SCAN:ERR[ <reason>]       scan failed / timeout
ERR:UNKNOWN               unknown command (normal in compat for RSSI_START)
ERR:<VERB>:<code>         e.g. ERR:LISTAP:busy, ERR:RSSI_START:radio, ERR:CMD:args,
                          ERR:STA_START:busy (sweep running), ERR:STA_START:radio (channel refused)
```

## Time limits

| What | Value | Where |
|---|---|---|
| IDENT wait | 2.4 s, `HELLO` every 400 ms | FAP `session.c` |
| LISTAP sweep | 25 s (× 3 with `LISTAP 3`) | FAP; the original uses the same value |
| consecutive sweep timeouts while searching → error | 3 | FAP |
| RSSI stream without a value → “not seen” / “OLD”, beep pauses | 3 s (AP), 8 s (station) | FAP `beep.h` |
| keep-alive `PING` in the stream | 10 s | FAP |
| scan abort in the own firmware | 30 s | firmware `config.h` |
| RSSI stream ends without a command | 60 s | firmware `config.h` |
| station overview ends without a command (`STAS:END`) | 60 s | firmware `config.h` |
| station overview: no `STAS:` line → “no response” | 4 s | FAP `session.c` |
| station overview: RSSI counts as current | 10 s | FAP `sta_table.h` |
| station disappears from the table | 300 s | firmware and FAP |

## Versioning

- `proto` in `IDENT` is the protocol version. The FAP enables wrf/2 functions only with `proto>=2`
  **and** a matching `feat` word. New abilities come as new `feat` words; unknown
  words are ignored (forward compatible).
- Example: `sta_scan` came with firmware 0.2.0, `proto` stayed 2. FAP 0.2.0+ with firmware 0.1.0
  (without `sta_scan`) does not offer the station overview; FAP 0.1.0 ignores `sta_scan`.
- The station search (FAP 0.3.0) needs `rssi_track` and a station list (`sta_scan`); it adds no new command.
- Unknown line prefixes are counted and ignored, not treated as errors.
