# Hardware-Testplan

Nur in eigenen oder ausdrücklich erlaubten Umgebungen testen. Die neue FAP sendet nur
`HELLO`, `LISTAP`, `STOP` (bzw. `RSSI_START`/`RSSI_STOP`/`STA_START`/`STA_STOP`/`PING` bei eigener Firmware) – alles passiv.
Übersicht, was schon wie getestet ist: `TESTMATRIX.md`.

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

## 5. Stationsübersicht und neue Oberfläche (Firmware 0.2.0, FAP 0.2.0)

Vorher: eigenes Handy mit dem eigenen WLAN verbinden und ein Video laufen lassen (erzeugt Datenverkehr).

| # | Testfall | Erwartung |
|---|---|---|
| 5.1 | Board-Info | `Stationsscan: verfuegbar` |
| 5.2 | Netze → eigenes Netz → OK | AP-Details: BSSID, Kanal, Schutz, „Stationen: nicht gesucht“ |
| 5.3 | Rechts (Stationen) | „startet, Kanal n“, nach ≤ 2 s „Kanal n \| 1s \| … Fr.“ |
| 5.4 | Handy surft | Handy-MAC (meist „zufällig“) erscheint als „wahrsch. zugeordnet“ (gefüllter Punkt), RSSI-Wert, „0s“ |
| 5.5 | Handy näher/weiter weg | RSSI der Handy-Zeile ändert sich |
| 5.6 | Handy-WLAN ausschalten | ggf. „Abmeldung gesehen“ (Kreuz); RSSI nach 10 s `--`; Eintrag verschwindet nach 5 min |
| 5.7 | Handy-WLAN wieder an | „Anmeldung gesehen“ (halber Punkt), dann „wahrsch. zugeordnet“ |
| 5.8 | OK auf Station, Hoch/Runter | 10 Detailzeilen, „Verbindung: unbekannt (passiv)“; OK = Legende |
| 5.9 | Links/Rechts in der Liste | Filter „nur zugeordnet“ ↔ alle, Auswahl bleibt auf derselben MAC |
| 5.10 | Board während Stationsübersicht abziehen | nach ≤ 4 s „KEINE ANTWORT“, Zurück funktioniert |
| 5.11 | Zurück aus Stationen | Board meldet `STAS:END` (Debug-Rohzeilen), danach RSSI-Suche weiter möglich |
| 5.12 | 2,4-GHz- und 5-GHz-Netz je einmal | notieren, ob Stationen mit `D` (Uplink) erscheinen oder nur mit `R` |
| 5.13 | FAP 0.2.0 mit Original-Firmware | AP-Details „FW 0.2 nötig“, Rechts zeigt keinen Stationsmodus; Scan und Suche wie 0.1.0 |
| 5.14 | Regression: RSSI-Suche auf eigenen Router | wie 4.x: ~2 Werte/s, Trend/Peak, Zurück sendet `RSSI_STOP` |
| 5.15 | Lesbarkeit | alle Ansichten ohne abgeschnittene Zeichen; lange SSIDs enden mit `..` |

Ergebnisse mit Datum, Firmwareständen und Auffälligkeiten in `CHANGELOG.md` unter „Hardwaretests“ eintragen.
