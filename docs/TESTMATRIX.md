# Testmatrix

Stand 0.2.0, 15.12.2026. **Host/Mock/Simulator** heißt: auf dem PC ohne Board und ohne Flipper.
Das sagt nichts darüber, ob der Funkchip die Frames wirklich empfängt. **Hardware** steht getrennt.

## Automatisch (Host, Mock, Simulator)

| Bereich | Werkzeug | Art | Ergebnis 0.2.0 |
|---|---|---|---|
| FAP-Kern: Parser, AP-Tabelle, Filter, Session, Stationen | `build/test_core` | Unit + Mock-UART | 274 bestanden, 0 fehlgeschlagen |
| Firmware-Kern: Befehle, Formate, Beacon-Parser, Stationszuordnung, Zustände | `build/test_firmware` | Unit + Mock-Funk | 440 bestanden (inkl. Integration), 0 fehlgeschlagen |
| Integration FAP-Session ↔ Firmware-Kern (Scan, Suche, Stationen, Abziehen, Wiederkehr) | `build/test_firmware` | In-Memory-Verbindung, Mock-Frames | in den 440 enthalten, bestanden |
| UI-Layout: 27 Zustände aller Ansichten | `build/ui_preview` | Host-Renderer, **Mock-Daten**, echte Flipper-Schriften | 27 Bilder, 0 Layoutfehler |
| Testwerkzeug ↔ Firmware-Simulator (inkl. Stationen) | `tools/wrf_serial_test.py --sim` | Simulator, synthetische `SIM`-Stationen | 28 OK, 0 WARN, 0 FAIL |
| Web-Flasher-Protokoll und Fehlerfälle; Simulator-Stationszeilen | `node tools/test_webflasher.mjs` | Protokoll-Simulator | 32 bestanden, 0 fehlgeschlagen |
| Web-Seite im Simulatormodus (`?sim=1`): Kennung, Scan, Stationen, Stopp | Browser | Simulator | manuell geprüft: Tabelle füllt sich, `STA_STOP` → `STAS:END`, keine Konsolenfehler |
| FAP-Build | `ufbt` (SDK 1.5.1, API 88.2) | Compiler + APPCHK | ohne Warnungen und Fehler |
| Firmware-Build | `tools/build_firmware.ps1` | Compiler | ohne Warnungen im eigenen Code |

Wichtige abgedeckte Fehlerfälle: keine Treffer, UART-Timeout (keine `STAS:`-Zeile), Board abgezogen und
wieder da, Tabelle voll, unbekannte/alte Firmware (Feature fehlt), Original-Firmware (`STA:`-Zeilen),
ungültige Zeilen (Gruppen-MAC, falsche Belege, RSSI ohne Alter, `zuletzt` > `zuerst`, Frames 0),
Ablehnung `ERR:STA_START:*`, Firmware-Ende `STAS:END`, Busy während Sweep, Moduswechsel
Stationen → RSSI-Suche, Shutdown sendet `STA_STOP`.

## Hardware

| Test | Firmware / FAP | Ergebnis |
|---|---|---|
| Web-Flasher schreibt Firmware auf das 5Ghost-Board | 0.1.0 | bestanden laut Nutzerangabe (kein Log) |
| Scan 2,4 + 5 GHz, RSSI-Suche auf dem Flipper | 0.1.0 / 0.1.0 | „funktioniert sehr gut“ laut Nutzerangabe (kein Log, keine Messwerte) |
| Flash von 0.2.0 | 0.2.0 | **noch nicht durchgeführt** |
| Stationsübersicht (`HARDWARE_TESTPLAN.md` §5) | 0.2.0 / 0.2.0 | **noch nicht durchgeführt** |
| Neue Oberfläche auf dem echten Display | – / 0.2.0 | **noch nicht durchgeführt** |
| Regression RSSI-Suche mit FAP 0.2.0 | 0.2.0 / 0.2.0 | **noch nicht durchgeführt** |
| FAP 0.2.0 mit Original-Firmware (Stationen deaktiviert) | Original / 0.2.0 | **noch nicht durchgeführt** |
| `tools/wrf_serial_test.py --port` mit Stationen | 0.2.0 | **noch nicht durchgeführt** |

Ergebnisse von Hardwaretests bitte mit Datum und Log in `CHANGELOG.md` → „Hardwaretests“ eintragen.
