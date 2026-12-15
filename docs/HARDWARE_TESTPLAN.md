# Hardware-Testplan

Nur in eigenen oder ausdrücklich erlaubten Umgebungen testen. Die neue FAP sendet nur
`HELLO`, `LISTAP`, `STOP` (bzw. `RSSI_START`/`RSSI_STOP`/`PING` bei eigener Firmware) – alles passiv.

## 1. Ausgangszustand dokumentieren (vor jeder Installation)

- [ ] Flipper-Firmware + Version (Einstellungen → Info) notieren.
- [ ] Original-App 2.9.0 starten → About: Board-Firmware-Version notieren.
- [ ] Original-FAP-Datei + `SHA256SUMS.txt` aus Release v2.9.0 lokal sichern.
- [ ] Board-Revision / Aufdruck fotografieren.

## 2. Installation der neuen FAP

- [ ] `wifi_rssi_finder.fap` installieren; Original-App bleibt im Menü und startet weiter normal.
- [ ] Neue App starten **ohne** Board: Menü erscheint, „Scan starten“ → Timeout-Fehler nach ≤ 25 s, kein Hänger.
- [ ] Board-Info zeigt „keine IDENT-Antwort“.
- [ ] Back aus jedem Bildschirm, App beenden, danach Original-App starten → funktioniert (UART/Expansion wieder frei).

## 3. Mit Board (Original-Firmware)

| # | Testfall | Erwartung |
|---|---|---|
| 3.1 | Start | Board-Info: `brand=5GHOST`, `fw=…`, Modus „kompatibel (LISTAP)“ |
| 3.2 | Scan | nach ~11 s AP-Liste; 2,4- und 5-GHz-Einträge; BSSID unten sichtbar |
| 3.3 | kein AP in Reichweite (Schirmung / Keller) | leere Liste, kein Absturz |
| 3.4 | viele APs (> 64) | 64 Einträge, Board-Info zeigt „verworfen n“ |
| 3.5 | Mesh: gleiche SSID, mehrere BSSIDs | getrennte Zeilen |
| 3.6 | eigener Test-AP mit SSID `a|b` und `Café` | Anzeige `a|b` bzw. `Caf??`; Debug-Rohzeile notieren (offene Frage 1) |
| 3.7 | verstecktes eigenes Netz | `<versteckt>` |
| 3.8 | Suche auf eigenen AP | Wert ca. alle 11 s, „vor Ns“ zählt hoch, Trend/Peak reagieren beim Bewegen |
| 3.9 | eigenen AP ausschalten während Suche | „nicht gesehen“-Zählung steigt, Wert springt **nicht** auf 0 dBm |
| 3.10 | Back während laufendem Sweep | Liste zeigt „warte..“, danach wieder bedienbar; kein doppelter LISTAP (Debug-Log) |
| 3.11 | Board während Suche abziehen | nach 3 Timeouts Fehlermeldung, Back funktioniert |
| 3.12 | CSV-Log an, 2 min suchen | Datei unter `/ext/apps_data/wifi_rssi_finder/track_*.csv`, Fehlwerte als leere Felder |
| 3.13 | Einstellungen ändern, App neu starten | Werte bleiben erhalten (`settings.txt`) |
| 3.14 | App mehrfach starten/beenden | Original-App danach weiterhin funktionsfähig |
| 3.15 | Antwort auf `STOP` während Sweep | Debug-Log notieren (offene Frage 3) |

## 4. Eigene Firmware (Ablauf: `FLASH_AND_TEST.md`)

- [ ] Recovery-Nachweis in `RECOVERY.md` eingetragen; separates BW16-Board zuerst, falls vorhanden
- [ ] `python tools/wrf_serial_test.py --port COMx` → 0 FAIL, Log aufheben
- [ ] über USB (`Serial`, 115200) im seriellen Monitor: `HELLO` → `IDENT:brand=WRF…`, `LISTAP` liefert `AP2:`-Zeilen
      mit realistischen SSIDs/Kanälen/RSSI auf 2,4 **und** 5 GHz, Abschluss `SCAN:OK` nach ~11 s
- [ ] `RSSI_START <bssid> <kanal>` auf eigenen AP: Werte ändern sich beim Entfernen/Annähern
- [ ] Verdrahtung Flipper 13/14 ↔ BW16 PB1/PB2 (`Serial1`) prüfen und hier eintragen
- [ ] IDENT zeigt `brand=WRF;proto=2`, Board-Info „schnell (RSSI_START)“
- [ ] Suche liefert ~2 Werte/s; Back sendet `RSSI_STOP`, Board antwortet `RSSI:END`
- [ ] App ohne Back beenden (z. B. Flipper neu starten) → Board beendet Stream nach ≤ 60 s selbst
- [ ] unbekannte Firmwareversion (z. B. `proto=3`) → App bleibt bedienbar

Ergebnisse mit Datum, Firmwareständen und Auffälligkeiten in `CHANGELOG.md` unter „Hardwaretests“ eintragen.
