# Flashen und Testen – Schritt für Schritt

Reihenfolge einhalten. Jeder Schritt sagt, was du erwarten solltest und was zu tun ist, wenn es anders aussieht.
Alle Befehle im Projektordner in PowerShell ausführen.

**Was beim Flashen passiert:** Das Realtek-Werkzeug schreibt drei Dateien –
Bootloader ab `0x08000000` und `0x08004000`, die App ab `0x08006000` (bis `0x080AB000`).
„Erase All Flash“ ist im Skript fest abgeschaltet. Der UID-Sektor am Ende (`0x081FF000`) liegt
außerhalb dieser Bereiche.

**Restrisiko (nicht beweisbar ohne Hardware):** Der Quellcode genau dieser Werkzeugversion (1.1.3) ist nicht
veröffentlicht. Belegt sind: Der Probelauf zeigt die Option `Disable`, und die Vorgängerquelle löscht nur die Bereiche
der geschriebenen Dateien. Wer ein zweites, einfaches BW16-Board hat, testet zuerst dort (`-Target TestBoard`).

**Zwei Wege zum Flashen:**
- **Im Browser:** https://wasabicover258.github.io/Flipper-RSSI/ (Chrome/Edge). Verbinden, Häkchen setzen, „Firmware flashen“, danach
  direkt auf der Seite testen. Gleiche Sicherungen wie das Skript, zusätzlich Prüfsumme des UID-Sektors vorher/nachher.
- **Per Skript:** `tools/flash_firmware.ps1` (Schritt 2 unten), Test mit `tools/wrf_serial_test.py`.

Die Schritte 0, 1, 4 und 5 gelten für beide Wege.

---

## 0. Vorbereitung (einmalig, 5 Minuten)

```powershell
python -m pip install pyserial
```

- Original-App-Backup: `SD/apps/GPIO/5ghost_wifi_lab*.fap` auf den PC kopieren (qFlipper → Datei-Manager).
- Original-App starten → About: **Board-Firmware-Version notieren** (erwartet 2.9.0).
- Board **vom Flipper abziehen** und per USB-C an den PC. COM-Port herausfinden:

```powershell
Get-PnpDevice -Class Ports -PresentOnly | Select-Object FriendlyName
```
Erwartet: `USB-SERIAL CH340 (COMx)`. Fehlt er: CH340-Treiber installieren (Windows Update bietet ihn meist an).

### 0b. Optional, aber sehr nützlich: Original-Firmware über USB ansehen
```powershell
python tools\wrf_serial_test.py --port COM5 --skip-track
```
Sendet nur `HELLO`, `LISTAP`, `STOP`. Ergebnis notieren:
- Antwortet `IDENT:brand=5GHOST…` → die Original-Firmware spricht (auch) auf der USB-UART.
- Keine Antwort → die Original-Firmware spricht vermutlich nur auf der anderen UART (PB1/PB2), was die Annahme
  „Flipper an `Serial1`“ stützt.

## 1. Recovery-Nachweis (Pflicht vor `-Target 5Ghost`)

1. Board vom Flipper getrennt, USB-C am PC.
2. In Chrome/Edge `https://flash.pingequa.com/devices/bw16-5ghost` öffnen und die **Original-Firmware 2.9.0** flashen.
3. Board wieder an den Flipper → Original-App → About zeigt 2.9.0, ein Scan liefert Netze.
4. In `docs/RECOVERY.md` die Zeile in der Tabelle ersetzen, genau in diesem Format (Datum TT.MM.JJJJ, Ergebnis „erfolgreich“):
   ```
   | 15.12.2026 | Browser-Flasher, Chrome | 2.9.0 → 2.9.0 | erfolgreich |
   ```
Damit ist bewiesen, dass du jederzeit zum Original zurückkommst. Ohne diese Zeile verweigert das Flash-Skript `-Target 5Ghost`.

## 2. Eigene Firmware flashen

Board vom Flipper getrennt, USB-C am PC:
```powershell
powershell -ExecutionPolicy Bypass -File tools\flash_firmware.ps1 -Port COM5 -Target 5Ghost
```
Das Skript baut die Firmware, vergleicht alle drei Images mit `dist\firmware\SHA256SUMS.txt`, zeigt den exakten
Werkzeugaufruf und fragt nach `FLASH`. Erst dann wird geschrieben.

| Problem | Lösung |
|---|---|
| hängt bei „Please enter the upload mode“ / Fehler beim Verbinden | erneut mit `-ManualDownloadMode -SkipBuild`; wenn das Skript dazu auffordert: BURN halten, RST kurz drücken, BURN loslassen |
| „Port nicht gefunden“ | COM-Nummer aus Schritt 0 prüfen; Kabel mit Datenleitungen verwenden |
| Abbruch nach dem Start des Uploads | Board ist unverändert oder im Download-Modus: RST drücken; notfalls Schritt 1 (Browser-Flasher) |

Nach „Fertig“: einmal **RST** drücken.

## 3. Firmware über USB testen (ohne Flipper)

```powershell
python tools\wrf_serial_test.py --port COM5
```
Erwartet (Auszug):
```
[INFO] Startmeldung - WRF firmware 0.1.0 ready, radio=ok, ...
[OK  ] HELLO -> IDENT - IDENT:brand=WRF;fw=0.1.0;proto=2;feat=listap,rssi_track
[OK  ] LISTAP Dauer - ~11 s
[OK  ] Netze gefunden - n gesamt, x × 2,4 GHz, y × 5 GHz
[INFO] Firmware-Diagnose - sweep finished, channels refused by driver: 0
[OK  ] RSSI-Rate - ~2 Zeilen/s
Ergebnis: … 0 FAIL
```
Dann gezielt den eigenen Router verfolgen und dabei durch die Wohnung gehen:
```powershell
python tools\wrf_serial_test.py --port COM5 --bssid AA:BB:CC:DD:EE:FF --track-seconds 60
```
Die Startmeldung erscheint nur, wenn das Skript beim RST schon läuft. Sonst steht dort nichts, das ist kein Fehler.

Jeder Lauf schreibt ein Log nach `logs\serial_test_*.log` – bei Problemen dieses Log mitschicken.

| Beobachtung | Bedeutung / nächster Schritt |
|---|---|
| `radio=FAIL` in der Startmeldung | WLAN-Treiber startet nicht – Log mitschicken |
| keine Antwort auf HELLO | RST drücken; falls Board im Download-Modus hängt (nach Flashen), einmal ab- und anstecken |
| 0 Netze, aber Router in der Nähe | Promiscuous-Empfang klappt nicht – Log mitschicken |
| nur 2,4 GHz, `channels refused` > 0 | Treiber lehnt 5-GHz-Kanäle wegen des SDK-Standard-Ländercodes ab (Firmware ändert ihn bewusst nicht) |
| RSSI-Rate ~2/s, aber viele `---` | Ziel-AP auf diesem Kanal schwach/nicht hörbar; Kanal prüfen |

## 4. Mit dem Flipper testen

1. `dist\wrf_rssi_finder-0.1.0-api88.2.fap` per qFlipper nach `SD/apps/GPIO/` kopieren
   (Flipper-Firmware Official 1.5.x / API 88.x; bei anderer Firmware siehe `docs/BUILD.md`).
2. USB-C vom Board abziehen, Board auf den Flipper stecken.
3. Flipper → Apps → GPIO → **WiFi RSSI Finder** (die App fragt beim Start mit `HELLO` nach dem Board) → **Board-Info**.
   - zeigt `Board: WRF`, `Firmware: 0.1.0`, `Protokoll: 2`, `Modus: schnell (RSSI_START)` → die Flipper-UART ist
     richtig verbunden. **Bitte notieren, das klärt die offene Pin-Frage.**
   - zeigt `Board: keine IDENT-Antwort` → die Flipper-Pins erreichen die Firmware nicht. In **Einstellungen → Debug**
     einschalten, App neu starten, Board-Info erneut öffnen (zeigt die letzten Rohzeilen) und ein Foto schicken.
   - Dann **Scan starten** → **AP-Liste / Suche** → Netz wählen → Suche: Werte sollten etwa zweimal pro Sekunde kommen.
4. Danach `docs/HARDWARE_TESTPLAN.md` Abschnitt 4 abarbeiten, Ergebnisse in `CHANGELOG.md` → „Hardwaretests“.

## 5. Zurück zur Original-Firmware

Wie Schritt 1: Board vom Flipper trennen, Browser-Flasher, Original 2.9.0. Die Original-App funktioniert danach
wieder wie vorher. Die neue App stört die Original-App nicht und kann installiert bleiben.
