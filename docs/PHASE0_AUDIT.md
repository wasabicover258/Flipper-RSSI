# Phase 0 – inventory of 5Ghost WiFi Lab

State: 2026-12-15 · Checked checkout: `legacy/5g` = `https://github.com/pingequalab/5ghost-wifi-lab`,
commit `b3f68d5` (“release: v2.9.0 lockstep + RGB Pro”), tag `v2.9.0`. No submodules.

The legacy code lies unchanged under `legacy/5g/` and is only read. All line references
refer to this commit.

## 1. File list (legacy code)

| Path | Content |
|---|---|
| `5ghost_wifi_lab.fap` | precompiled FAP 2.9.0 (185 180 B) |
| `fap/` | **source code of the FAP** (C, ~14 650 lines; `ghost5.c` alone 9 862) |
| `fap/application.fam` | manifest: `appid="5ghost_wifi_lab"`, `entry_point="ghost5_app"`, `fap_libs=["assets","hwdrivers"]` |
| `fap/uart_helper.c/.h`, `ring_buffer.c/.h` | UART line reader (origin jamisonderek, MIT) |
| `fap/ident_parse.c/.h` | parser for the `IDENT:` answer (PINGEQUA, “clean-room”) |
| `fap/files/oui.txt` | OUI starter list (source: Wireshark `manuf`) |
| `fap/files/portals/*.html` | captive portal pages (evil portal function) |
| `fap/images/`, `assets/`, `fap/screenshots/` | graphics, screenshots |
| `tools/test_oui_lookup.c` | the only host test in the repo |
| `README.md`, `CHANGELOG.md`, `fap/changelog.md` | documentation |
| `LICENSE`, `NOTICE.md`, `fap/NOTICE.md` | license / attribution |

**Not present:** board firmware source code, firmware binary, build scripts for the
firmware, `tools/bw16.py` (mentioned in the CHANGELOG, but not in the repo).
GitHub releases (v2.8.0 – v2.9.0) contain only `.fap` files and `SHA256SUMS.txt`.

## 2. Licenses

| Component | License | Evidence |
|---|---|---|
| FAP source code | MIT, © 2026 PINGEQUA, © 2025 gorebrau | `LICENSE` lines 1–8 |
| `uart_helper.*`, `ring_buffer.*` | MIT (jamisonderek / CodeAllNight) | `NOTICE.md`, `@author CodeAllNight` |
| board firmware | **closed/proprietary** | `README.md` line 121: “app MIT · fw closed” |
| delfyRTL firmware (predecessor, not part of the repo) | GPLv3 | `NOTICE.md` |
| `oui.txt` | derived from Wireshark `manuf` – license of the data **unclear** (Wireshark: GPLv2; raw data IEEE) | header of `fap/files/oui.txt` |

Consequences:
- MIT code may be reused with the copyright notice. The new FAP takes over **no** code
  verbatim, but implements the parser anew; the protocol format (facts) is quoted with evidence.
- The original firmware is not decompiled. Own firmware is only possible from public
  SDK sources (see section 4).
- `oui.txt` is **not** taken over until origin and license are clarified.

## 3. FAP build steps (original)

- Tool: `ufbt` (the README names two builds, `.gitignore` contains `.ufbt/`, `dist/`).
- Two target APIs: **88.2** (Official 1.5.1, Unleashed, RogueMaster) and **87.1** (Momentum mntm-012,
  Official 1.4.3) – `README.md` lines 224–229.
- Note from README line 83: `strtok` and `strcat` are blocked in the official firmware.
- The expansion service must be disabled **before** taking the USART (`ghost5.c` lines 9835–9837,
  CHANGELOG line 95).

## 4. Firmware/SDK availability

- Original firmware: only via the browser flasher `flash.pingequa.com/devices/bw16-5ghost`;
  sources not available → **feature parity not reachable.**
- CHANGELOG lines 386–388 name “Ameba 3.1.7” (Realtek Ameba Arduino package for AmebaD) as the base and
  lines 425–426 the 128 B UART RX ring (`SERIAL_BUFFER_SIZE`, `RingBuffer.h`). From that follows (assumption, not
  verified at the time): an own firmware can be built with the public Ameba Arduino package.
- Open at the time: license of the precompiled Realtek libraries in the Arduino package, board pinout (BW16
  UART to the Flipper), boot loader/download mode of the 5Ghost board.
- ~~Status: firmware build BLOCKED~~ → addendum 2026-12-15: (a) toolchain installed, radio API and
  licenses checked, own firmware compiled (`docs/FIRMWARE.md`); (b) download mode documented
  (flasher page), Flipper UART pin still an assumption; (c) recovery **still untested** – the flash script
  refuses `-Target 5Ghost` until `RECOVERY.md` records it. (The user later flashed 0.1.0 with the web flasher.)

## 5. Confirmed UART facts

Physical: Flipper `FuriHalSerialIdUsart` (USART1, GPIO pins 13 TX / 14 RX), **115200 baud**
(`uart_helper.c` line 170), line end `\n`, the send helper appends `\n` (`uart_helper.c` lines 254–256).
Firmware side RX ring only **128 B** → keep command lines clearly shorter (CHANGELOG lines 425–430).

| Command (FAP → board) | Answer(s) | Evidence | For the new FAP |
|---|---|---|---|
| `HELLO` | `IDENT:brand=5GHOST;fw=2.8.0;proto=1;caps=…;board=…;auth=…;uid=…` | `ghost5.c` lines 2472, 9516–9519; `ident_parse.h` | yes |
| `LISTAP` | n × `AP:idx\|ssid\|bssid\|ch\|security\|rssi\|pmf`, optionally `APX:idx\|ht=..\|off=..\|cc=..\|pc=..`, ending `SCAN:OK` | `ghost5.c` lines 2578, 9149–9251; CHANGELOG line 401 | yes |
| `LISTAP 3` | as above, 3 rounds merged | `ghost5.c` line 2576 | yes (optional) |
| `STOP` | – | `ghost5.c` lines 2431, 9855 | yes (on exit) |
| `REGION US/EU/JP/LAB` | – | `ghost5.c` lines 993–999 | **no** (no silent region change) |
| `BLESCAN` | `BLE:idx\|type\|addr\|rssi\|mfg\|name`, `BLERAW:…`, `BLE:OK` | `ghost5.c` lines 6559, 9252–9317 | later (phase 5+) |
| any unknown command | `ERR:UNKNOWN` | `ghost5.c` lines 9494–9502 | error path |
| general error | `ERR:<VERB>:<code>`, `ERR:AUTH` | `ghost5.c` lines 9494–9515 | error path |

Field semantics of `AP:` (documented):
- `ssid` may be empty (hidden network); fields are split by hand, not with `strtok`
  (`ghost5.c` lines 9154–9157). **No escaping**: a `|` in the SSID shifts fields – how the firmware handles
  that is not documented (open question).
- `ch` > 14 ⇒ 5 GHz (`ghost5.c` lines 815–816). Scanned: 2.4 GHz 1–13, 5 GHz 36–165 incl. DFS (README line 174).
- `security` = Realtek bit mask (`WEP 0x1, TKIP 0x2, AES 0x4, SHARED 0x8000, WPA 0x200000, WPA2 0x400000,
  WPA3 0x800000`, `ghost5.c` lines 49–56).
- `pmf`: 0 = off, 1 = optional/capable, ≥2 = required, missing with old firmware (`ghost5.c` lines 741–743, 9190–9192).
- Duration: 38 channels × 280 ms ≈ **10.6 s** per sweep; original timeout 50 × 500 ms = 25 s (`ghost5.c` lines 351, 2896–2904).

**Not present:** a command for continuous RSSI measurement of a single BSSID. In compat mode the RSSI search
can only evaluate repeated `LISTAP` sweeps (≈ 1 value / 11 s).

## 6. Feature matrix

| Existing feature | Source evidence | Firmware need | Risk | Status / next action |
|---|---|---|---|---|
| passive AP scan 2.4/5 GHz | `LISTAP`, `ghost5.c` lines 2578, 9149 | original FW ≥ 2.7.x | low | **implemented anew** (compat mode) |
| PMF/security display | `ghost5.c` lines 49–56, 741 | as above | low | **implemented anew** |
| merging of several scans | `LISTAP 3`, `ap_merge.c` | FW ≥ 2.8.0 | low | **implemented anew** (own merge by BSSID in the FAP) |
| channel map | computed from `AP:` lines, CHANGELOG lines 361–365 | none extra | low | **implemented anew** (in the FAP) |
| firmware info (version, caps) | `HELLO`/`IDENT:` | all | low | **implemented anew** (display, no auth gating) |
| RSSI search | – (new) | `LISTAP` is enough; faster only with own FW | medium (slow rate) | **implemented anew**; fast mode later done with the own firmware (`RSSI_START`), station search and beep in 0.3.0 |
| BLE scan | `BLESCAN`, `ghost5.c` lines 6559, 9256 | original FW | low | **later** (phase 5, format documented) |
| OUI vendor names | `oui_lookup.c`, `files/oui.txt` | none | license unclear | **not available** until the data origin is clarified; a reader for an own file supplied by the user would be possible |
| region setting | `REGION …` | original FW | radio law | **excluded on purpose** (no silent change) |
| RGB LED control | `RGB*`, `rgb_config.c` | FW ≥ 2.8.0 | low, no use | **not taken over** |
| GATT recon (active connect) | `BLEGATTPROBE` | original FW | active access to other people's devices | **excluded on purpose** |
| deauth, beacon spam, evil portal, create AP | `DEAUTH*`, `BEACONSPAM`, `PORTAL`, `APSTART` | – | disruption / credential capture | **excluded on purpose** (safety limit of the briefing) |
| handshake/PMKID capture, guided audit | `CAPTURE`, `PMKID`, `guided_audit.c` | – | password attack | **excluded on purpose** |
| BLE advert replay, iBeacon spoof, BadBLE HID | `BLEADV`, `BLEIBEACON`, `BADBLE*` | – | spoofing / injection | **excluded on purpose** |

## 7. Open questions

1. How does the original firmware escape `|`, control characters and non-ASCII bytes in SSIDs?
   (Test: create an AP with SSID `a|b` and a UTF-8 SSID and log the raw line.)
2. Maximum length of an `AP:` line? The FAP cuts to 160 B (`ghost5.c` line 9158).
3. Does the firmware answer `STOP` during a running `LISTAP`? The original FAP always waits for `SCAN:OK`/timeout.
4. Board revision and which BW16 UART (PA7/PA8 or PB1/PB2) is on the Flipper header. Download mode documented meanwhile (`docs/FIRMWARE.md`).
5. Is there also `SCAN:ERR` as an answer to `LISTAP` (CHANGELOG line 431 names it for `SCAN`)? The new FAP treats it as an error to be safe.

## 8. Recovery plan

1. **Before anything else:** write down the version of the existing board firmware (original app → About, or the
   `IDENT:` line in the debug view of the new FAP).
2. Save the original FAP (`5ghost_wifi_lab-official-api88.2.fap` or `…-api87.1.fap`) + `SHA256SUMS.txt` of
   release v2.9.0 locally. The new FAP has its own `appid` and replaces nothing.
3. Firmware recovery = browser flasher `https://flash.pingequa.com/devices/bw16-5ghost` (according to README line 84).
   This way must be **run successfully once with the original firmware** before an own firmware is flashed.
4. Until then: no flashing. The new FAP only talks to the existing firmware (read-only commands
   `HELLO`, `LISTAP`, `STOP`).
