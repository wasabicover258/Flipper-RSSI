# Own BW16 firmware – status

**In short:** the firmware **compiles reproducibly** for the BW16 (Realtek AmebaD Arduino package 3.1.7,
board “Ai-Thinker BW16”). Version 0.1.0 was flashed with the web flasher according to the user (scan and RSSI
search work). **Version 0.2.0 (station overview) is not tested on hardware.** App 0.3.0 (station search, beep)
needs **no firmware change**: it uses the existing `RSSI_START` with a station's MAC.
Flashing and testing: **`docs/FLASH_AND_TEST.md`** (step by step). For the 5Ghost board the flash script first
requires a recorded recovery proof (`RECOVERY.md`).

## Files

| File | Content | Status |
|---|---|---|
| `config.h` | versions, limits, time limits | done |
| `uart_protocol.c/.h` | bounded line reception, command parser, answer formats (wrf/2) | done, host tested |
| `app_main.c/.h` | state machine IDLE / SCANNING / TRACKING / STATIONS, timeouts, `STOP` | done, host tested |
| `sta_track.c/.h` | passive station assignment from header fields (since 0.2.0) | done, host tested |
| `beacon_parse.c/.h` | beacon/probe response parser (SSID, DS/HT channel, RSN/WPA, PMF), transmitter address `wrf_frame_ta` | done, host tested |
| `wifi_scan.h` | radio backend interface (receive only) | done |
| `wifi_scan_ameba.cpp` | backend for the RTL8720DN via promiscuous reception | **compiles; scan and AP search work per user (0.1.0); stations untested** |
| `firmware.ino` | Arduino entry, UART on `Serial` and `Serial1` | compiles; works per user (0.1.0) |
| `tests/` | mock backend, unit and integration tests | 450 checks green |
| `tests/sim_main.c` | host simulator (core + mock, synthetic `SIM` stations) for `tools/wrf_serial_test.py` | test tool 32/32 OK |

Behaviour on the board:
- The radio is switched on at start; boot message on USB: `# WRF firmware 0.2.0 ready, radio=ok|FAIL`.
- RSSI search (`RSSI_START <mac> <channel>`): promiscuous reception fixed on the channel; for each frame the
  callback compares the transmitter address (address 2) with the target and sums the RSSI. Every 500 ms the mean
  is reported. The target can be an AP or a station (`PROTOCOL.md` → `RSSI_START` target).
- Station overview (`STA_START`): promiscuous reception fixed on the AP's channel; every frame is passed to
  `sta_track_frame()` in the callback under `rtw_enter_critical` (headers only, length ≥ 24). Every second the
  table is copied under the same lock and reported.
- Channels the driver refuses (`wifi_set_channel` ≠ 0, e.g. because of the SDK's default country code) are
  skipped instead of being assigned wrongly; after every sweep on USB: `# sweep finished, channels refused by driver: N`.
- `RSSI_START` on a refused channel → `ERR:RSSI_START:radio`.
- Lines starting with `#` go to `Serial` (USB) only; the FAP ignores unknown lines anyway.

## Documented SDK facts (package `realtek:AmebaD@3.1.7`)

Paths relative to `packages/realtek/hardware/AmebaD/3.1.7/`.

| Used | Evidence |
|---|---|
| `int wifi_set_promisc(rtw_rcr_level_t, void (*cb)(unsigned char*, unsigned int, void*), unsigned char len_used)` | `system/component/common/api/wifi/wifi_conf.h:850` |
| `RTW_PROMISC_ENABLE_2 = 3` “all 802.11 packets”, `RTW_PROMISC_DISABLE = 0` | `system/component/common/drivers/wlan/realtek/include/wifi_constants.h:550-555` |
| `int wifi_set_channel(int)` – “listening channel for promiscuous mode” | `wifi_conf.h:416-422` |
| `int wifi_on(rtw_mode_t)`, `RTW_MODE_PROMISC`; the SDK itself enters promiscuous mode with `wifi_on(RTW_MODE_PROMISC)` | `wifi_conf.h:506`, `wifi_constants.h:443`, `wifi_conf.c:3203-3216` (`wifi_enter_promisc_mode`) |
| callback contract: `buf` = raw 802.11 frame (FC at byte 0, DA `buf+4`, SA `buf+10`), `userdata` = `ieee80211_frame_info_t*` with `rssi` | Realtek example `system/component/common/api/wifi/wifi_promisc.c:388-446` (`promisc_callback_all`, `promisc_test_all`) |
| `ieee80211_frame_info_t { …; signed char rssi; }` | `system/component/common/drivers/wlan/realtek/include/wifi_structures.h:211-224` |
| `void LwIP_Init(void)` before `wifi_on` (as in the Arduino core) | `system/component/common/api/lwip_netconf.h:58`, `cores/ambd/wifi_drv.cpp:71-77` |
| include order (wiring.h, then the SDK in `extern "C"`) | `cores/ambd/wifi_drv.cpp:1-22` |
| `CONFIG_PROMISC` active | `system/component/common/drivers/wlan/realtek/include/autoconf.h:246` |
| BW16: `Serial` = LOG UART PA7/PA8, `Serial1` = LP UART PB1 (TX) / PB2 (RX) | `variants/rtl8720dn_bw16/variant.h:53-58, 114-119` |
| stations: `RTW_PROMISC_ENABLE_2 = 3 /**< Fetch all 802.11 packets*/` also delivers data frames | `…/include/wifi_constants.h:553` |
| stations: address fields and To/From DS read as in the Realtek example | `system/component/common/api/wifi/wifi_promisc.c:388-433` |
| `millis()` in the callback (counter read only) | `cores/ambd/wiring.c:76` |

**Licenses:** SDK sources and headers from Realtek: Apache-2.0 (file headers, e.g. `wifi_conf.h`).
Repository `Ameba-AIoT/ameba-arduino-d`: MIT (according to GitHub). The precompiled libraries
(`variants/common_libs/lib_wlan.a` and others) have no license file of their own in the package. See
`THIRD_PARTY_NOTICES.md`.

## Board facts (browser flasher `flash.pingequa.com/devices/bw16-5ghost`, read on 2026-12-15)

- USB-C with a CH340 USB serial converter on the LOG UART (PA7/PA8), 115200 baud.
- Download mode: automatic via DTR/RTS or hold BURN + tap RST + release BURN.
- **Unplug from the Flipper before flashing.**
- Flash 2 MB from `0x08000000`; the flasher **keeps the last sector (UID)**. The original app checks
  `auth=`/`uid=` from this area. → Never use “Erase All Flash”.

## Still open

1. **Which UART is on the Flipper header** is not documented. The predecessor project delfyRTL connects the
   Flipper to `Serial1` (README wiring RX1/TX1 → Flipper 13/14; the sketch reads commands from `Serial1`).
   Counter hint: `variant.h:82-83` comments PB1/PB2 on the Ai-Thinker reference board with “connect with USB chip”.
   Both apply to other boards; for the 5Ghost board neither is documented.
   *Countermeasure:* the firmware listens on **both** UARTs and answers on the one the command came from.
   The fact that 0.1.0 works on the Flipper according to the user shows that one of the two is connected.
2. **Runtime behaviour** – scan and RSSI search (0.1.0) work on the 5Ghost board according to the user
   (no logs). **Station overview (0.2.0) and station search (app 0.3.0) not tested on hardware**; limits in
   `AUDIT_CLIENTS_UI.md` §2.5. Whether a station's own frames are received depends on the same limits.
3. **Recovery proof** (`RECOVERY.md`) – required by the flash script for `-Target 5Ghost`.
4. License of the Realtek binary libraries for redistribution (`THIRD_PARTY_NOTICES.md`).

## Building

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1
```
Installs the package into a short working folder if needed (`%TEMP%\wrfbuild`), compiles with
`--warnings all` and puts the image into `dist\firmware\`. **Uploads nothing to a board.**

Reason for the short folder: the package's GCC 6.5 aborts on paths over 260 characters
(`CreateProcess: No such file or directory`, `bits/c++allocator.h: No such file or directory`).
The script therefore maps the folder temporarily as a drive with `subst` and removes the mapping at the end.

Result 0.2.0 (2026-12-15): no warnings in the own code; `km0_km4_image2.bin` 675 840 bytes,
SHA-256 `fcf5ce6010df56c181059feb28580f8dfa9e2565e3df524c6581b8ac12bc48d5`. Boot loader images unchanged from 0.1.0.
All images in `dist/firmware/SHA256SUMS.txt`. Version 0.1.0 (`d407f889…`) is in the git history (commit `81cf937`).
Release 0.3.0 changed no firmware source code; only test files (`tests/wifi_scan_mock.c`, `tests/sim_main.c`,
`tests/test_firmware.c`) were extended.

## Uploading

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost   # or -Target TestBoard
```
Flow and troubleshooting: `docs/FLASH_AND_TEST.md`. The script

- requires a successful row in the table of `RECOVERY.md` for `-Target 5Ghost`,
- rebuilds and compares `km0_boot_all.bin`, `km4_boot_all.bin` and `km0_km4_image2.bin` in the tool folder with `dist/firmware/SHA256SUMS.txt`,
- checks that the app image ends before the last sector (`0x08006000` + size < `0x081FF000`),
- enforces `EraseFlash=Disable` (menu `boards.txt:125-128`), shows the tool call with `--dry-run` and waits for the input `FLASH`.

Evidence on the upload tool (`ameba_d_tools` 1.1.3):
- `platform.txt:148`: call `upload_image_tool_windows.exe <toolpath> <port> {board} <auto_mode> <erase_flash> <speed>`.
- The dry run (`--dry-run`) really shows: `… "COM99" "{board}" "Enable" "Disable" 1500000`.
- The text messages in the tool name only `km0_boot_all.bin`, `km4_boot_all.bin`, `km0_km4_image2.bin`
  plus “Start Erase Flash”/“Erase flash done!” for the option Enable (read as strings, not disassembled).
- Published predecessor source `Ameba_misc/Autoflash_patch/src/upload_image_tool.cpp` (repo `Ameba-AIoT/ameba-arduino-d`):
  `flash_map` 0x8000000 / 0x8004000 / 0x8006000 (lines 164-167); only these regions are erased, in file size (lines 848-850).
- **Not documented:** the source of exactly 1.1.3 is not published. So test on a separate board first, if
  you have one.
