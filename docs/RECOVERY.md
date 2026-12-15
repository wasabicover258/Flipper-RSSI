# Recovery / rollback

## Removing the new FAP

The new app replaces nothing. To remove it:
- delete `SD/apps/GPIO/wifi_rssi_finder.fap`
- optionally delete `SD/apps_data/wifi_rssi_finder/` (settings, CSV logs)

The original app (`appid 5ghost_wifi_lab`, data under `apps_data/5ghost_wifi_lab/`) is never read or written by
the new app.

## Restoring the original FAP

Release v2.9.0 from `https://github.com/pingequalab/5ghost-wifi-lab/releases`:
- Official 1.5.1 / Unleashed / RogueMaster → `5ghost_wifi_lab-official-api88.2.fap`
- Momentum mntm-012 / Official 1.4.3 → `5ghost_wifi_lab-momentum-api87.1.fap`
Compare the checksum with `SHA256SUMS.txt`, copy to `SD/apps/GPIO/`.

## Restoring the original board firmware

According to the original README (line 84) via the browser flasher:
`https://flash.pingequa.com/devices/bw16-5ghost` (Chromium/Firefox desktop, USB).

**This way is not tested by this project yet.** Before any own firmware goes onto the 5Ghost board:
1. Run the flasher once with the current original firmware.
2. Then original app → About: check the version, check a scan.
3. Record the result (date, flasher version, firmware version, browser) here.

Write the entry exactly like this (date YYYY-MM-DD or DD.MM.YYYY, result “success”), otherwise
`tools/flash_firmware.ps1` does not recognise it:
`| 2026-12-15 | browser flasher, Chrome | 2.9.0 → 2.9.0 | success |`

| Date | Flasher | Firmware before → after | Result |
|---|---|---|---|
| – | – | – | not done yet |

As long as this table is empty: **no flashing** of own firmware with `tools/flash_firmware.ps1 -Target 5Ghost`.
(The web flasher asks for the same confirmation as a checkbox.)

### Documented board facts (flasher page, read on 2026-12-15)

- Download mode: automatic via DTR/RTS through the CH340, otherwise hold BURN → tap RST → release BURN.
- **Unplug the board from the Flipper** before flashing.
- Flash 2 MB from `0x08000000`; the flasher **keeps the last sector (UID)**. The original app reads
  `auth=`/`uid=` from the board identity; if this sector were lost, the original app might not be usable
  any more – and the flasher might **not** be able to repair that.

### Switching between own versions

Own firmware 0.1.0 ↔ 0.2.0: same three regions, same flasher, identical boot loader images.
Back to 0.1.0: `FLASH_AND_TEST.md` section 6. FAP 0.3.0 runs with firmware 0.2.0 (everything), 0.1.0 (no station
list, so no station search either) and with the original firmware (no fast mode, no stations).
FAP 0.3.0 needs **no** firmware change compared with 0.2.0.

### Rules for own firmware

1. Test on a **separate** BW16 board first, never first on the only 5Ghost board.
2. Never use “Erase All Flash” (`EraseFlash=Enable`); only `EraseFlash=Disable`.
3. With `EraseFlash=Disable` the upload tool writes only the boot loaders and the app (`0x08000000`–`0x080AB000`);
   the UID sector from `0x081FF000` stays outside. Shown by a dry run, the tool's messages and the
   predecessor source (`FIRMWARE.md` → upload). The exact source of version 1.1.3 is not published, so a
   residual risk remains. Reading the sector before/after is not possible with these tools.
   The web flasher compares the checksum of the last sector before and after instead.
4. Way back: browser flasher with the original firmware (the table above must show a successful run).
