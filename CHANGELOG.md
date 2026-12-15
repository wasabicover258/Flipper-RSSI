# Änderungsprotokoll

## 0.1.0 – 15.12.2026

### Phase 0 – Audit
- Original-Repository `pingequalab/5ghost-wifi-lab` @ `b3f68d5` (v2.9.0) nach `legacy/5g` geklont,
  unverändert (`git status` sauber). Bericht: `docs/PHASE0_AUDIT.md`.

### Phase 1–3 – neue FAP `wifi_rssi_finder`
- Eigene appid/Name/Datenverzeichnis (`/ext/apps_data/wifi_rssi_finder/`); kein Code aus der Original-FAP übernommen.
- UART-Client mit Expansion-Freigabe, begrenzter Zeilenlänge, sauberem Schließen bei jedem Exit.
- Parser für `IDENT:`, `AP:` (robust gegen `|` in SSID), `AP2:`, `SCAN:OK/ERR`, `RSSI:`, `ERR:`.
- AP-Tabelle über mehrere Scans, getrennt nach BSSID; Sortierung RSSI/SSID/Kanal; Kanalübersicht 2,4/5 GHz.
- RSSI Finder: Ziel-BSSID, Median/Mittelwert (Fenster 1–15), Trend mit Hysterese, Peak-Hold,
  Verlaufsgraph, Alter des letzten Werts, Fehlwerte nie als 0 dBm, Hinweis „keine Distanz“.
- Zustandsmaschine IDLE → PROBING → SCANNING → AP_LIST → TRACKING → STOPPING/ERROR;
  nie zwei Befehle gleichzeitig; Timeouts; Fehlerzustand nach 3 Sweep-Timeouts.
- Optionales CSV-Log, Einstellungen persistent, Board-Info/Debugansicht mit Rohzeilen.
- Build: SDK 1.5.1, API 88.2, APPCHK ohne gesperrte Symbole.

### Phase 4 – Firmware-Prototyp (Kern)
- Protokoll wrf/2 (`docs/PROTOCOL.md`), Befehlsparser, Antwortformate, Zustandsmaschine, Mock-Backend.
- Ameba-Funk-Backend (`wifi_scan_ameba.cpp`): passiver Empfang über `wifi_set_promisc(RTW_PROMISC_ENABLE_2)`
  und `wifi_set_channel`, 38 Kanäle à 280 ms; RSSI-Verfolgung über Frames der Ziel-BSSID. Keine Sendefunktionen,
  keine Änderung von Sendeleistung oder Region. Alle SDK-Aufrufe mit Fundstelle in `docs/FIRMWARE.md`.
- Beacon-/Probe-Response-Parser (`beacon_parse.c`): SSID, Kanal (DS/HT), RSN/WPA/WEP, PMF.
- Sketch `firmware.ino`: lauscht auf `Serial` (USB/LOG) und `Serial1` (PB1/PB2), antwortet auf dem Eingangsport.
- Build mit arduino-cli 1.6.0 + `realtek:AmebaD@3.1.7`, Board `Ai-Thinker_BW16`: 684 796 Byte,
  reproduzierbar (zwei Builds bit-identisch). **Nicht geflasht, auf Hardware ungetestet.**

### Flash- und Testvorbereitung
- Firmware: Funkmodul beim Start einschalten, Startmeldung auf USB; vom Treiber abgelehnte Kanäle werden
  übersprungen (vorher: falsche Kanalzuordnung möglich); Diagnosezeile nach jedem Sweep.
- `tools/flash_firmware.ps1`: Recovery-Nachweis für 5Ghost, Hash-Vergleich aller drei Images, Bereichsprüfung,
  `EraseFlash=Disable` erzwungen, Probelauf, Bestätigung `FLASH`. Schutzprüfungen ohne Board getestet.
- `tools/wrf_serial_test.py`: automatischer USB-Test (IDENT, CAPS, PING, Fehlerpfade, Scan, Abbruch, RSSI-Stream),
  Monitor-Modus, Log-Datei; mit Original-Firmware nur `HELLO`/`LISTAP`/`STOP`.
- Host-Simulator `build/wrf_sim.exe`; `docs/FLASH_AND_TEST.md`.

### Web-Flasher (GitHub Pages)
- `site/`: Board per Web Serial verbinden (COM-Port-Auswahl im Browser), Firmware flashen, über USB testen
  (Kennung, Scan, RSSI-Verfolgung), FAP und Firmware herunterladen; Simulator-Modus `?sim=1`.
- Download-Protokoll nach Realteks veröffentlichter Quelle (`upload_image_tool.cpp`), durchgehend 115200 Baud;
  nur die drei Image-Bereiche werden gelöscht/geschrieben, Prüfsummen-Kontrolle danach, Prüfsumme des letzten
  Sektors (UID) vorher/nachher; bricht vor jedem Löschen ab, wenn diese Abfrage nicht klappt.
- `tools/test_webflasher.mjs`: 27 Prüfungen gegen den Protokoll-Simulator (u. a. kein Byte außerhalb der
  drei Bereiche verändert, Fehlerfälle). Workflow `.github/workflows/pages.yml`: Tests, dann Veröffentlichung.
- `THIRD_PARTY_NOTICES.md`; `tools/build_firmware.ps1` lädt arduino-cli 1.6.0 bei Bedarf selbst (SHA-256 geprüft).

### Tests
- Host: 158 (FAP-Kern) + 304 (Firmware, Beacon-Parser, Integration) Prüfungen grün;
  Testwerkzeug gegen Simulator 22 OK / 0 FAIL.

### Hardwaretests
- noch keine (siehe `docs/HARDWARE_TESTPLAN.md`).
