# Recovery / Rollback

## Neue FAP entfernen

Die neue App ersetzt nichts. Entfernen:
- `SD/apps/GPIO/wifi_rssi_finder.fap` löschen
- optional `SD/apps_data/wifi_rssi_finder/` (Einstellungen, CSV-Logs) löschen

Die Original-App (`appid 5ghost_wifi_lab`, Daten unter `apps_data/5ghost_wifi_lab/`) wird von der
neuen App nie gelesen oder geschrieben.

## Original-FAP wiederherstellen

Release v2.9.0 von `https://github.com/pingequalab/5ghost-wifi-lab/releases`:
- Official 1.5.1 / Unleashed / RogueMaster → `5ghost_wifi_lab-official-api88.2.fap`
- Momentum mntm-012 / Official 1.4.3 → `5ghost_wifi_lab-momentum-api87.1.fap`
Prüfsumme gegen `SHA256SUMS.txt` vergleichen, nach `SD/apps/GPIO/` kopieren.

## Original-Board-Firmware wiederherstellen

Laut Original-README (Z. 84) über den Browser-Flasher:
`https://flash.pingequa.com/devices/bw16-5ghost` (Chromium/Firefox Desktop, USB).

**Dieser Weg ist noch nicht getestet.** Bevor irgendeine eigene Firmware auf das 5Ghost-Board kommt:
1. Den Flasher einmal mit der aktuellen Original-Firmware durchlaufen lassen.
2. Danach Original-App → About: Version prüfen, Scan prüfen.
3. Ergebnis (Datum, Flasher-Version, Firmware-Version, Browser) hier eintragen.

Eintrag genau so (Datum TT.MM.JJJJ, Ergebnis „erfolgreich“), sonst erkennt `tools/flash_firmware.ps1` ihn nicht:
`| 15.12.2026 | Browser-Flasher, Chrome | 2.9.0 → 2.9.0 | erfolgreich |`

| Datum | Flasher | Firmware vorher → nachher | Ergebnis |
|---|---|---|---|
| – | – | – | noch nicht durchgeführt |

Solange diese Tabelle leer ist: **kein Flashen** eigener Firmware auf das 5Ghost-Board.

### Belegte Board-Fakten (Flasher-Seite, abgerufen 15.12.2026)

- Download-Modus: automatisch per DTR/RTS über den CH340, sonst BURN halten → RST tippen → BURN loslassen.
- Board **vom Flipper trennen**, bevor geflasht wird.
- Flash 2 MB ab `0x08000000`, der Flasher **bewahrt den letzten Sektor (UID)**. Die Original-App liest
  `auth=`/`uid=` aus der Board-Kennung; geht dieser Sektor verloren, ist die Original-App womöglich
  nicht mehr nutzbar – das ließe sich mit dem Flasher eventuell **nicht** reparieren.

### Zwischen eigenen Versionen wechseln

Eigene Firmware 0.1.0 ↔ 0.2.0: gleiche drei Bereiche, gleicher Flasher, Bootloader-Images identisch.
Ablauf zurück zu 0.1.0: `FLASH_AND_TEST.md` Abschnitt 6. FAP 0.2.0 läuft mit Firmware 0.1.0 (ohne Stationen)
und mit der Original-Firmware (ohne RSSI-Schnellmodus und ohne Stationen).

### Regeln für eigene Firmware

1. Erst auf einem **separaten** BW16-Board testen, nie zuerst auf dem einzigen 5Ghost-Board.
2. Nie „Erase All Flash“ (`EraseFlash=Enable`) verwenden; nur `EraseFlash=Disable`.
3. Das Upload-Werkzeug schreibt bei `EraseFlash=Disable` nur Bootloader und App (`0x08000000`–`0x080AB000`),
   der UID-Sektor ab `0x081FF000` liegt außerhalb. Belegt durch Probelauf, Werkzeugmeldungen und die
   Vorgängerquelle (`FIRMWARE.md` → Hochladen). Die exakte Quelle von Version 1.1.3 ist nicht veröffentlicht,
   ein Restrisiko bleibt. Ein Auslesen des Sektors vorher/nachher ist mit den vorhandenen Werkzeugen nicht möglich.
4. Rückweg: Browser-Flasher mit Original-Firmware (Tabelle oben muss einen erfolgreichen Durchlauf zeigen).
