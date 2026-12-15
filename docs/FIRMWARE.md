# Eigene BW16-Firmware – Stand

**Kurz:** Die Firmware **kompiliert reproduzierbar** für den BW16 (Realtek AmebaD Arduino-Paket 3.1.7,
Board „Ai-Thinker BW16“). Version 0.1.0 wurde laut Nutzerangabe per Web-Flasher geflasht (Scan und RSSI-Suche
funktionieren). **Version 0.2.0 (Stationsübersicht) ist auf Hardware ungetestet.**
Flashen und Testen: **`docs/FLASH_AND_TEST.md`** (Schritt für Schritt). Für das 5Ghost-Board verlangt das
Flash-Skript zuerst einen eingetragenen Recovery-Nachweis (`RECOVERY.md`).

## Dateien

| Datei | Inhalt | Status |
|---|---|---|
| `config.h` | Versionen, Grenzen, Zeitlimits | fertig |
| `uart_protocol.c/.h` | begrenzte Zeilenannahme, Befehlsparser, Antwortformate (wrf/2) | fertig, host-getestet |
| `app_main.c/.h` | Zustandsmaschine IDLE / SCANNING / TRACKING / STATIONS, Timeouts, `STOP` | fertig, host-getestet |
| `sta_track.c/.h` | passive Stationszuordnung aus Header-Feldern (ab 0.2.0) | fertig, host-getestet |
| `beacon_parse.c/.h` | Beacon-/Probe-Response-Parser (SSID, DS/HT-Kanal, RSN/WPA, PMF) | fertig, host-getestet |
| `wifi_scan.h` | Schnittstelle Funk-Backend (nur Empfang) | fertig |
| `wifi_scan_ameba.cpp` | Backend für RTL8720DN über Promiscuous-Empfang | **kompiliert, Laufzeit ungetestet** |
| `firmware.ino` | Arduino-Einstieg, UART auf `Serial` und `Serial1` | **kompiliert, Laufzeit ungetestet** |
| `tests/` | Mock-Backend, Unit- und Integrationstests | 440 Prüfungen grün |
| `tests/sim_main.c` | Host-Simulator (Kern + Mock, synthetische `SIM`-Stationen) für `tools/wrf_serial_test.py` | Testwerkzeug 28/28 OK |

Verhalten auf dem Board:
- Funkmodul wird beim Start eingeschaltet; Startmeldung auf USB: `# WRF firmware 0.2.0 ready, radio=ok|FAIL`.
- Stationsübersicht (`STA_START`): Promiscuous-Empfang fest auf dem Kanal des AP; jeder Frame wird im Callback
  unter `rtw_enter_critical` an `sta_track_frame()` übergeben (nur Header, Länge ≥ 24). Jede Sekunde wird die
  Tabelle unter derselben Sperre kopiert und ausgegeben.
- Kanäle, die der Treiber ablehnt (`wifi_set_channel` ≠ 0, z. B. wegen des SDK-Standard-Ländercodes), werden
  übersprungen statt falsch zugeordnet; nach jedem Sweep auf USB: `# sweep finished, channels refused by driver: N`.
- `RSSI_START` auf einen abgelehnten Kanal → `ERR:RSSI_START:radio`.
- Zeilen mit `#` gehen nur auf `Serial` (USB); die FAP ignoriert unbekannte Zeilen ohnehin.

## Belegte SDK-Fakten (Paket `realtek:AmebaD@3.1.7`)

Pfade relativ zu `packages/realtek/hardware/AmebaD/3.1.7/`.

| Verwendet | Nachweis |
|---|---|
| `int wifi_set_promisc(rtw_rcr_level_t, void (*cb)(unsigned char*, unsigned int, void*), unsigned char len_used)` | `system/component/common/api/wifi/wifi_conf.h:850` |
| `RTW_PROMISC_ENABLE_2 = 3` „all 802.11 packets“, `RTW_PROMISC_DISABLE = 0` | `system/component/common/drivers/wlan/realtek/include/wifi_constants.h:550-555` |
| `int wifi_set_channel(int)` – „listening channel for promiscuous mode“ | `wifi_conf.h:416-422` |
| `int wifi_on(rtw_mode_t)`, `RTW_MODE_PROMISC`; das SDK selbst wechselt in den Promiscuous-Modus per `wifi_on(RTW_MODE_PROMISC)` | `wifi_conf.h:506`, `wifi_constants.h:443`, `wifi_conf.c:3203-3216` (`wifi_enter_promisc_mode`) |
| Callback-Vertrag: `buf` = roher 802.11-Frame (FC an Byte 0, DA `buf+4`, SA `buf+10`), `userdata` = `ieee80211_frame_info_t*` mit `rssi` | Realtek-Beispiel `system/component/common/api/wifi/wifi_promisc.c:388-446` (`promisc_callback_all`, `promisc_test_all`) |
| `ieee80211_frame_info_t { …; signed char rssi; }` | `system/component/common/drivers/wlan/realtek/include/wifi_structures.h:211-224` |
| `void LwIP_Init(void)` vor `wifi_on` (wie im Arduino-Core) | `system/component/common/api/lwip_netconf.h:58`, `cores/ambd/wifi_drv.cpp:71-77` |
| Include-Reihenfolge (wiring.h, dann SDK in `extern "C"`) | `cores/ambd/wifi_drv.cpp:1-22` |
| `CONFIG_PROMISC` aktiv | `system/component/common/drivers/wlan/realtek/include/autoconf.h:246` |
| BW16: `Serial` = LOG-UART PA7/PA8, `Serial1` = LP-UART PB1 (TX) / PB2 (RX) | `variants/rtl8720dn_bw16/variant.h:53-58, 114-119` |
| Stationen: `RTW_PROMISC_ENABLE_2 = 3 /**< Fetch all 802.11 packets*/` liefert auch Daten-Frames | `…/include/wifi_constants.h:553` |
| Stationen: Adressfelder und To/From-DS so gelesen wie im Realtek-Beispiel | `system/component/common/api/wifi/wifi_promisc.c:388-433` |
| `millis()` im Callback (nur Zählerlesen) | `cores/ambd/wiring.c:76` |

**Lizenzen:** SDK-Quellen und -Header von Realtek: Apache-2.0 (Dateiköpfe, z. B. `wifi_conf.h`).
Repository `Ameba-AIoT/ameba-arduino-d`: MIT (laut GitHub). Die vorkompilierten Bibliotheken
(`variants/common_libs/lib_wlan.a` u. a.) haben im Paket keine eigene Lizenzdatei. Für den privaten
Gebrauch unkritisch; **vor einer Weitergabe eigener Firmware-Binärdateien klären.**

## Board-Fakten (Browser-Flasher `flash.pingequa.com/devices/bw16-5ghost`, abgerufen 15.12.2026)

- USB-C mit CH340-USB-Seriell-Wandler am LOG-UART (PA7/PA8), 115200 Baud.
- Download-Modus: automatisch über DTR/RTS oder BURN halten + RST tippen + BURN loslassen.
- **Vor dem Flashen vom Flipper abziehen.**
- Flash 2 MB ab `0x08000000`; der Flasher **bewahrt den letzten Sektor (UID)**. Die Original-App prüft
  `auth=`/`uid=` aus diesem Bereich. → Niemals „Erase All Flash“ verwenden.

## Noch offen

1. **Welche UART am Flipper-Header liegt**, ist nicht belegt. Das Vorgängerprojekt delfyRTL verbindet den
   Flipper mit `Serial1` (README-Verdrahtung RX1/TX1 → Flipper 13/14; Sketch liest Befehle aus `Serial1`).
   Gegenhinweis: `variant.h:82-83` kommentiert PB1/PB2 beim Ai-Thinker-Referenzboard mit „connect with USB chip“.
   Beides gilt für andere Boards; für das 5Ghost-Board ist keines belegt.
   *Gegenmaßnahme:* Die Firmware lauscht auf **beiden** UARTs und antwortet auf der, von der der Befehl kam.
   *Nachweis:* Durchgangsprüfung Flipper-Pin 13/14 ↔ BW16 PB1/PB2 bzw. PA7/PA8, oder Hardwaretest 4.3.
2. **Laufzeitverhalten** – Scan und RSSI-Suche (0.1.0) laut Nutzerangabe auf dem 5Ghost-Board funktionsfähig
   (keine Logs). **Stationsübersicht (0.2.0) auf Hardware ungetestet**; Grenzen siehe `AUDIT_CLIENTS_UI.md` §2.5.
3. **Recovery-Nachweis** (`RECOVERY.md`) – Voraussetzung für jedes Flashen.
4. Lizenz der Realtek-Binärbibliotheken für eine Weitergabe.

## Bauen

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1
```
Installiert das Paket bei Bedarf in einen kurzen Arbeitsordner (`%TEMP%\wrfbuild`), kompiliert mit
`--warnings all` und legt das Image unter `dist\firmware\` ab. **Lädt nichts auf ein Board.**

Grund für den kurzen Ordner: Die GCC 6.5 des Pakets bricht bei Pfaden über 260 Zeichen ab
(`CreateProcess: No such file or directory`, `bits/c++allocator.h: No such file or directory`).
Das Skript bindet den Ordner deshalb vorübergehend per `subst` als Laufwerk ein und löst ihn am Ende wieder.

Ergebnis 0.2.0 (15.12.2026): keine Warnungen im eigenen Code; `km0_km4_image2.bin` 675 840 Byte,
SHA-256 `fcf5ce6010df56c181059feb28580f8dfa9e2565e3df524c6581b8ac12bc48d5`. Bootloader-Images unverändert gegenüber 0.1.0.
Alle Images in `dist/firmware/SHA256SUMS.txt`. Version 0.1.0 (`d407f889…`) liegt im Git-Verlauf (Commit `81cf937`).

## Hochladen

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost   # oder -Target TestBoard
```
Ablauf und Fehlerbehebung: `docs/FLASH_AND_TEST.md`. Das Skript

- verlangt bei `-Target 5Ghost` eine erfolgreiche Zeile in der Tabelle von `RECOVERY.md`,
- baut neu und vergleicht `km0_boot_all.bin`, `km4_boot_all.bin` und `km0_km4_image2.bin` im Werkzeugordner mit `dist/firmware/SHA256SUMS.txt`,
- prüft, dass das App-Image vor dem letzten Sektor endet (`0x08006000` + Größe < `0x081FF000`),
- erzwingt `EraseFlash=Disable` (Menü `boards.txt:125-128`), zeigt den Werkzeugaufruf per `--dry-run` und wartet auf die Eingabe `FLASH`.

Belege zum Upload-Werkzeug (`ameba_d_tools` 1.1.3):
- `platform.txt:148`: Aufruf `upload_image_tool_windows.exe <toolpfad> <port> {board} <auto_mode> <erase_flash> <speed>`.
- Probelauf (`--dry-run`) zeigt tatsächlich: `… "COM99" "{board}" "Enable" "Disable" 1500000`.
- Die Textmeldungen im Werkzeug nennen nur `km0_boot_all.bin`, `km4_boot_all.bin`, `km0_km4_image2.bin`
  sowie „Start Erase Flash“/„Erase flash done!“ für die Option Enable (gelesen als Zeichenketten, nicht disassembliert).
- Veröffentlichte Vorgängerquelle `Ameba_misc/Autoflash_patch/src/upload_image_tool.cpp` (Repo `Ameba-AIoT/ameba-arduino-d`):
  `flash_map` 0x8000000 / 0x8004000 / 0x8006000 (Z. 164-167), gelöscht werden nur diese Bereiche in Dateigröße (Z. 848-850).
- **Nicht belegt:** Die Quelle genau von 1.1.3 ist nicht veröffentlicht. Darum wird zuerst auf einem separaten
  Board getestet, wenn vorhanden.
