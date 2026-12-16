# Flashing and testing – step by step

> **Update to app 0.3.0 (beep, station search, English):** only the Flipper app changes. Download
> `wifi_rssi_finder-0.3.1-api88.2.fap` from the web flasher page and replace the old file on the Flipper
> (`SD/apps/GPIO/wifi_rssi_finder.fap`). **The board keeps firmware 0.2.0, no reflash.**
>
> **Update from firmware 0.1.0 to 0.2.0** (needed for the station list): unplug the board from the Flipper,
> connect it on the web flasher page and “Flash firmware” (shows 0.2.0). Then “Identify board” on the page:
> `fw=0.2.0`, `feat=…sta_scan`. Back to 0.1.0: section 6.

Keep the order. Every step says what you should expect and what to do if it looks different.
Run all commands in PowerShell in the project folder.

**What happens when flashing:** the Realtek tool writes three files –
boot loaders from `0x08000000` and `0x08004000`, the app from `0x08006000` (up to `0x080AB000`).
“Erase All Flash” is switched off for good in the script. The UID sector at the end (`0x081FF000`) stays
outside these regions.

**Residual risk (cannot be proven without hardware):** the source code of exactly this tool version (1.1.3) is not
published. Documented: the dry run shows the option `Disable`, and the predecessor source erases only the regions
of the written files. If you have a second, plain BW16 board, test there first (`-Target TestBoard`).

**Two ways to flash:**
- **In the browser:** https://wasabicover258.github.io/Flipper-RSSI/ (Chrome/Edge). Connect, tick the boxes, “Flash firmware”, then
  test right on the page. Same safeguards as the script, plus the checksum of the UID sector before/after.
- **By script:** `tools/flash_firmware.ps1` (step 2 below), test with `tools/wrf_serial_test.py`.

Steps 0, 1, 4 and 5 apply to both ways.

---

## 0. Preparation (once, 5 minutes)

```powershell
python -m pip install pyserial
```

- Back up the original app: copy `SD/apps/GPIO/5ghost_wifi_lab*.fap` to the PC (qFlipper → file manager).
- Start the original app → About: **write down the board firmware version** (expected 2.9.0).
- **Unplug the board from the Flipper** and connect it to the PC via USB-C. Find the COM port:

```powershell
Get-PnpDevice -Class Ports -PresentOnly | Select-Object FriendlyName
```
Expected: `USB-SERIAL CH340 (COMx)`. If it is missing: install the CH340 driver (Windows Update usually offers it).

### 0b. Optional but very useful: look at the original firmware over USB
```powershell
python tools\wrf_serial_test.py --port COM5 --skip-track
```
Sends only `HELLO`, `LISTAP`, `STOP`. Write down the result:
- Answers `IDENT:brand=5GHOST…` → the original firmware (also) talks on the USB UART.
- No answer → the original firmware probably talks only on the other UART (PB1/PB2), which supports the
  assumption “Flipper on `Serial1`”.

## 1. Recovery proof (required before `-Target 5Ghost`)

1. Board unplugged from the Flipper, USB-C to the PC.
2. Open `https://flash.pingequa.com/devices/bw16-5ghost` in Chrome/Edge and flash the **original firmware 2.9.0**.
3. Board back on the Flipper → original app → About shows 2.9.0, a scan finds networks.
4. In `docs/RECOVERY.md` replace the row in the table, exactly in this format (date YYYY-MM-DD, result “success”):
   ```
   | 2026-12-15 | browser flasher, Chrome | 2.9.0 → 2.9.0 | success |
   ```
This proves that you can always get back to the original. Without this row the flash script refuses `-Target 5Ghost`.

## 2. Flashing the own firmware

Board unplugged from the Flipper, USB-C to the PC:
```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost
```
The script builds the firmware, compares all three images with `dist\firmware\SHA256SUMS.txt`, shows the exact
tool call and asks for `FLASH`. Only then is anything written.

| Problem | Solution |
|---|---|
| hangs at “Please enter the upload mode” / error when connecting | again with `-ManualDownloadMode -SkipBuild`; when the script asks: hold BURN, tap RST, release BURN |
| “Port not found” | check the COM number from step 0; use a cable with data lines |
| aborted after the upload started | the board is unchanged or in download mode: press RST; if needed step 1 (browser flasher) |

After “Done”: press **RST** once.

## 3. Testing the firmware over USB (without Flipper)

```powershell
python tools\wrf_serial_test.py --port COM5
```
Expected (excerpt):
```
[INFO] boot message - WRF firmware 0.2.0 ready, radio=ok, ...
[OK  ] HELLO -> IDENT - IDENT:brand=WRF;fw=0.2.0;proto=2;feat=listap,rssi_track,sta_scan
[OK  ] LISTAP duration - ~11 s
[OK  ] networks found - n total, x × 2.4 GHz, y × 5 GHz
[INFO] firmware diagnosis - sweep finished, channels refused by driver: 0
[OK  ] RSSI rate - ~2 lines/s
[OK  ] STAS status lines - ~1/s
[OK  ] stations observed - n   (0 is not an error: quiet devices)
== Station RSSI search
[OK  ] RSSI values - ...       (WARN “only gaps” = the station did not transmit, not an error)
Result: … 0 FAIL
```
Then track your own router on purpose and walk through the flat:
```powershell
python tools\wrf_serial_test.py --port COM5 --bssid AA:BB:CC:DD:EE:FF --track-seconds 60
```
Station overview for your own router (passive, headers only), e.g. 60 s, then 30 s search for the busiest station:
```powershell
python tools\wrf_serial_test.py --port COM5 --bssid AA:BB:CC:DD:EE:FF --skip-track --sta-seconds 60 --sta-track-seconds 30
```
The boot message appears only if the script is already running at RST. Otherwise nothing is shown there; that is not an error.

Every run writes a log to `logs\serial_test_*.log` – send this log along with any problem.

| Observation | Meaning / next step |
|---|---|
| `radio=FAIL` in the boot message | the WiFi driver does not start – send the log |
| no answer to HELLO | press RST; if the board hangs in download mode (after flashing), unplug and plug in once |
| 0 networks, but a router nearby | promiscuous reception does not work – send the log |
| only 2.4 GHz, `channels refused` > 0 | the driver refuses 5 GHz channels because of the SDK's default country code (the firmware does not change it on purpose) |
| RSSI rate ~2/s, but many `---` | target AP weak/not audible on this channel; check the channel |
| stations only with `R`, without RSSI | the board hears only the AP, not the devices (known limit, `AUDIT_CLIENTS_UI.md` §2.5) – please report |
| 0 stations, but `frames_bss` rises | only the AP's beacons were heard; devices quiet or on ac/ax rates – send the log |

## 4. Testing with the Flipper

1. Save `dist\wifi_rssi_finder-0.3.1-api88.2.fap` (or the download on the web flasher page) with qFlipper as
   `SD/apps/GPIO/wifi_rssi_finder.fap`
   (Flipper firmware Official 1.5.x / API 88.x; for other firmwares see `docs/BUILD.md`).
2. Unplug USB-C from the board, put the board on the Flipper.
3. Flipper → Apps → GPIO → **WiFi RSSI Finder** (the app asks for the board with `HELLO` at start) → **Board info**.
   - shows `Board: WRF`, `Firmware: 0.2.0`, `Protocol: 2`, `Mode: fast (RSSI_START)`, `Station scan: available` → the
     Flipper UART is connected correctly.
   - shows `Board: no IDENT answer` → the Flipper pins do not reach the firmware. Switch on **Settings → Debug**,
     restart the app, open Board info again (shows the last raw lines) and send a photo.
   - Then **Scan WiFi** → the list appears → choose your own network → **OK** (details) → **OK** = RSSI search:
     values should arrive about twice per second and the **beep** gets higher and faster when you walk towards
     the router. **Left/Right** switches the beep on or off.
   - **Back** → details → **Right** = stations: after a few seconds your own devices appear (e.g. a phone that is
     streaming). **OK** = station details, **OK** again = **RSSI search for this station**, with beep. **Back**
     returns to the station overview.
4. Then work through `docs/HARDWARE_TESTPLAN.md` sections 5 and 6, results in `CHANGELOG.md` → “Hardware tests”.

## 5. Back to the original firmware (section 6: back to WRF 0.1.0)

Like step 1: unplug the board from the Flipper, browser flasher, original 2.9.0. The original app works as
before afterwards. The new app does not disturb the original app and can stay installed.

## 6. Back to WRF 0.1.0

Firmware 0.1.0 and FAP 0.1.0 are unchanged in the git history (commit `81cf937`). Cleanest in a separate
working folder, so that sources, images and checksums match:
```powershell
git worktree add ..\Flipper-RSSI-0.1.0 81cf937
```
```powershell
cd ..\Flipper-RSSI-0.1.0; powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost
```
The script of that version rebuilds 0.1.0 and compares against its `SHA256SUMS.txt` (its messages are in German).
FAP 0.1.0 is there under `dist\wifi_rssi_finder-0.1.0-api88.2.fap`. Clean up afterwards:
`git worktree remove ..\Flipper-RSSI-0.1.0`.

FAP 0.3.0 also works with firmware 0.1.0 – only without the station list (and therefore without the station
search). Usually it is enough to roll back only the firmware.
