# Änderungsprotokoll

## 0.2.0 – 15.12.2026

### Audit
- `docs/AUDIT_CLIENTS_UI.md`: Stand vor 0.2.0, SDK-Nachweise für den Empfang von Daten-Frames, Zuordnungsregeln,
  Begriffe, Grenzen (ein Kanal, kein ac/ax-Dekodieren angenommen, zufällige MACs), BLOCKIERT: „aktuell verbunden“,
  OUI-Namen, Stationen mit Original-Firmware (`STASCAN` wird bewusst nicht genutzt).

### Firmware (wrf/2, `proto` bleibt 2, neues Feature-Wort `sta_scan`)
- `STA_START <bssid> <kanal>` / `STA_STOP`, Ausgabe `STAS:` (1/s), `STA2:` (geänderte Stationen), `STAS:END`;
  Fehler `ERR:STA_START:busy|radio`, `ERR:CMD:args`; Ende nach 60 s ohne Befehl.
- Neu `src/firmware/sta_track.c/.h`: Zuordnung nur aus Frame Control und Adressen, Belege `DRAUPL`,
  RSSI nur von Frames der Station, 32 Einträge, 300 s Ablauf, Verdrängung ab 60 s.
- `wifi_scan_ameba.cpp`: Stationsmodus im bestehenden Promiscuous-Callback, Kopie unter `rtw_enter_critical`.
- Version zentral in `config.h` (`WRF_FW_VERSION`); Build-, Flash- und Seitenskript lesen sie von dort.
- Image `km0_km4_image2.bin` SHA-256 `fcf5ce6010df56c1…`; Bootloader unverändert.

### FAP 0.2.0
- Stationsübersicht: AP-Details → Rechts. Liste mit Einschätzung (gefüllt = wahrsch. zugeordnet, halb = Anmeldung
  gesehen, leer = nur beobachtet, Kreuz = Abmeldung gesehen), MAC, RSSI oder `--`, Alter; Filter; Station-Details
  mit 10 Zeilen und Legende. Zustände: startet, läuft, keine Antwort, beendet, abgelehnt, Tabelle voll.
- Mit Firmware ohne `sta_scan` (0.1.0, Original) deaktiviert, mit Hinweis.
- Neue Oberfläche: zentrale Konstanten (`ui.h`), Renderer (`ui.c`), Ansichten (`views.c`), eigenes Menü,
  Statusleiste nur mit echten Werten, Hinweisleiste mit Tastensymbolen, AP-Details als Zwischenschritt,
  Dialoge (Board beschäftigt, Funktion nicht verfügbar), Auswahl an BSSID/MAC gebunden.
- `application.fam`: `fap_version` 0.2, neue Quellen. Build 51 804 Byte, SHA-256 `a0b8baa6c984a0cb…`.

### Web-Flasher und Werkzeuge
- Seite: Schaltfläche „Stationen“ je Netz (nur bei `sta_scan`), Stationstabelle mit Einschätzung und Belegen.
- Simulator (`?sim=1`) als Firmware 0.2.0 mit synthetischen Stationen `02:53:49:4D:00:xx`.
- `tools/wrf_serial_test.py`: Stationstest mit Feldprüfung (`--sta-seconds`), übersprungen ohne `sta_scan`.
- `tools/ui_preview/`: Schriften aus dem lokalen ufbt-SDK lesen, alle Ansichten als PNG rendern, Randprüfung.
- `tools/test_webflasher.mjs`: Version aus `config.h`, Prüfung der Simulator-Stationszeilen.

### Tests (alle ohne Hardware)
- FAP-Kern 274/274, Firmware + Integration 440/440, UI-Layout 27 Ansichten ohne Fehler,
  Testwerkzeug gegen Simulator 28 OK / 0 FAIL, Web-Flasher 32/32. Übersicht: `docs/TESTMATRIX.md`.

### Hardwaretests
- 0.1.0: geflasht und genutzt laut Nutzerangabe (Scan und RSSI-Suche funktionieren), ohne Logs.
- 0.2.0: **noch keine**. Ablauf: `docs/HARDWARE_TESTPLAN.md` §5.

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
