# Flipper RSSI – WiFi RSSI Finder für Flipper Zero + 5Ghost / BW16

Eigenständige Software für den PINGEQUA 5Ghost (BW16 / RTL8720DN) am Flipper Zero:
passive Dualband-AP-Übersicht, Kanalübersicht und eine RSSI-Suchhilfe für **eine** gewählte BSSID.
Nicht mit PINGEQUA verbunden. Die Original-App und die Board-Firmware bleiben unverändert.

> RSSI ist keine Distanzmessung. Die App zeigt nur einen relativen Trend.
> Nur in eigenen oder ausdrücklich erlaubten Umgebungen verwenden.

## Web-Flasher

**https://wasabicover258.github.io/Flipper-RSSI/** – Board per USB verbinden, COM-Port im Browser wählen, Firmware flashen, testen,
Flipper-App herunterladen. Braucht Chrome oder Edge am Desktop (Web Serial). Ausprobieren ohne Board:
[`?sim=1`](https://wasabicover258.github.io/Flipper-RSSI/?sim=1).

> Die Firmware ist **noch nicht auf echter Hardware getestet**. Vorher den Rückweg über den
> [offiziellen 5Ghost-Flasher](https://flash.pingequa.com/devices/bw16-5ghost) ausprobieren
> (siehe [docs/FLASH_AND_TEST.md](docs/FLASH_AND_TEST.md)).

## Struktur

```
legacy/5g/            Original-Repo v2.9.0, nur lokal für das Audit (nicht im Repository, siehe unten)
src/fap/              neue Flipper-App (appid wifi_rssi_finder)
  wifi_rssi_finder.c    App, Bildschirme, Lifecycle
  uart_client.c/.h      USART, Expansion, Zeilenannahme
  protocol.c/.h         Parser compat + wrf/2           (plattformunabhängig)
  session.c/.h          Zustandsmaschine                 (plattformunabhängig)
  ap_table.c/.h         AP-Tabelle, Kanalübersicht       (plattformunabhängig)
  rssi_filter.c/.h      Median/Mittel, Trend, Peak       (plattformunabhängig)
  storage.c/.h          Einstellungen, CSV
  tests/                Host-Tests
src/firmware/         eigene BW16-Firmware (wrf/2), kompiliert, nicht geflasht
docs/                 Audit, Protokoll, Build, Testplan, Recovery, Firmware-Status
tools/run_tests.sh    alle Host-Tests
tools/build_firmware.ps1  Firmware bauen (ohne Upload)
tools/flash_firmware.ps1  Firmware flashen (mit Prüfungen und Bestätigung)
tools/wrf_serial_test.py  Firmware über USB testen (ohne Flipper)
tools/test_webflasher.mjs  Web-Flasher gegen Protokoll-Simulator testen (Node)
tools/make_site.py    Release-Dateien in die Seite kopieren
site/                 Web-Flasher (GitHub Pages)
dist/                 gebaute FAP und Firmware-Images
```

## Schnellstart

```powershell
sh tools/run_tests.sh                       # Host-Tests
node tools/test_webflasher.mjs              # Web-Flasher gegen Simulator
cd src\fap; python -m ufbt                  # FAP bauen (SDK 1.5.1 / API 88.2)
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1   # Firmware bauen, kein Upload
```
Details: [docs/BUILD.md](docs/BUILD.md). Vor der Installation: [docs/HARDWARE_TESTPLAN.md](docs/HARDWARE_TESTPLAN.md).

Für die Zeilenverweise im Audit das Original-Repository lokal klonen (wird nicht mitversioniert):
```powershell
git -c core.longpaths=true clone https://github.com/pingequalab/5ghost-wifi-lab legacy/5g
```
```powershell
git -C legacy/5g checkout b3f68d5dd470f2ae4319bf521c25e214bce759d9
```

## Funktionsstatus

| Funktion | Status |
|---|---|
| Passiver AP-Scan 2,4 + 5 GHz (SSID, BSSID, Kanal, RSSI, Sicherheit, PMF) | neu implementiert (compat: Original-`LISTAP`) |
| Aktualisierung über mehrere Scans | neu implementiert |
| Kanalübersicht | neu implementiert |
| Firmware-Info (Version, Protokoll, Caps) | neu implementiert |
| RSSI Finder (Ziel-BSSID, Glättung, Trend, Peak, Verlauf, Alter) | neu implementiert |
| RSSI Finder Schnellmodus (~2 Werte/s) | implementiert in FAP + eigener Firmware; Firmware gebaut und flashbereit, **auf Hardware ungetestet**; 5Ghost-Board erst nach Recovery-Nachweis |
| CSV-Log, Einstellungen | neu implementiert |
| BLE-Übersicht | nicht verfügbar (Format belegt, für später) |
| OUI-Herstellernamen | nicht verfügbar (Lizenz der Daten ungeklärt) |
| Region setzen, RGB-LED | nicht übernommen / bewusst ausgeschlossen |
| Deauth, Beacon-Spam, Evil Portal, Handshake/PMKID, GATT-Probe, BLE-Spoofing | **bewusst ausgeschlossen** |

## Dokumente

- [Phase-0-Audit](docs/PHASE0_AUDIT.md) – Lizenz, belegte UART-Befehle, Funktionsmatrix, offene Fragen
- **[Flashen und Testen – Schritt für Schritt](docs/FLASH_AND_TEST.md)**
- [Protokoll](docs/PROTOCOL.md) · [Firmware-Status](docs/FIRMWARE.md) · [Recovery](docs/RECOVERY.md)
- [Änderungsprotokoll](CHANGELOG.md)

## Lizenz

MIT für allen eigenen Code (`LICENSE`). Fremdbestandteile der Firmware-Binärdateien und des
Web-Flashers: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
