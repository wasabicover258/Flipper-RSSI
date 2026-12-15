# Bauen und Testen

## Voraussetzungen

- Python 3.10+
- `ufbt` (Flipper-SDK + ARM-Toolchain): `python -m pip install --user ufbt`
- Host-C-Compiler für die Tests: gcc, clang oder `python -m pip install --user ziglang` (Standard im Skript)

## FAP bauen

```powershell
cd src\fap
python -m ufbt update          # einmalig: SDK des Release-Kanals (getestet: 1.5.1, API 88.2)
python -m ufbt                 # Ergebnis: src\fap\dist\wifi_rssi_finder.fap
```

Getesteter Build 0.2.0 (15.12.2026): SDK 1.5.1, `APPCHK` ohne Fehler, keine gesperrten Symbole,
`wifi_rssi_finder.fap` 51 804 Byte, SHA-256 `a0b8baa6c984a0cb61d80e5f741231f66f394e29b54637850e004c02230678d7`
(`dist/SHA256SUMS.txt`). Die FAP-Version steht in `src/fap/views.h` (`APP_VERSION`) und `application.fam`.

Für Momentum / Official 1.4.3 (API 87.x) muss gegen das SDK dieser Firmware gebaut werden:
`python -m ufbt update --url <SDK-zip-URL>` oder `--local <SDK.zip>` (SDK-Zip aus dem Release der
jeweiligen Firmware). **Noch nicht gebaut/getestet.**

Hinweise:
- `strtok`, `strcat`, `strnlen` sind in der Official-Firmware gesperrt und werden nicht verwendet.
- `application.fam` listet die Quellen explizit, damit `tests/` (mit `main()`) nicht in die FAP gelangt.

## Installieren (erst nach Hardware-Testplan Schritt 1–3)

```powershell
cd src\fap
python -m ufbt launch          # per USB installieren und starten
```
oder `wifi_rssi_finder.fap` mit qFlipper nach `SD/apps/GPIO/` kopieren.
Die Original-App `5ghost_wifi_lab` bleibt daneben installiert; beide nicht gleichzeitig starten.

## Host-Tests

```powershell
sh tools/run_tests.sh
```
Mit anderem Compiler: `CC=gcc sh tools/run_tests.sh`.
Erwartet (0.2.0): `274 passed, 0 failed` (FAP-Kern), `440 passed, 0 failed` (Firmware + Integration),
`27 screens, 0 with layout errors` (UI, nur mit ufbt-SDK) und unter Windows `28 OK, 0 WARN, 0 FAIL`
(Testwerkzeug gegen Simulator). Web-Flasher: `node tools/test_webflasher.mjs` → `32 passed, 0 failed`.

Abgedeckt: MAC/IDENT/AP/AP2/RSSI-Parser inkl. versteckter SSID, `|` in SSID, Nicht-ASCII,
zu lange Zeilen, ungültige Kanäle/MACs; AP-Tabelle (Mesh mit gleicher SSID, Ablauf, Kapazität);
Filter (Median/Mittel, Ausreißer, Fehlwerte ≠ 0 dBm, Trend, Peak-Hold, Ringpuffer);
Session-Zustandsmaschine (Probe, Scan, Tracking, Stop während Sweep, Timeouts, `SCAN:ERR`,
Fallback bei `ERR:` auf `RSSI_START`); Firmware-Parser/Formatter und ein Ende-zu-Ende-Test
FAP-Session ↔ Firmware über eine In-Memory-Verbindung.

Ab 0.2.0 zusätzlich: Station-Parser (`STA2:`/`STAS:`, Feldregeln), Stationstabelle der FAP (Reihenfolge,
Ablauf, RSSI-Alter), Session im Stationsmodus (alte/fremde Firmware, Warten, keine Antwort, Ende, Ablehnung,
Busy, Keepalive), Firmware-Zuordnung aller Frame-Arten, Tabelle voll/Verdrängung, Integration FAP ↔ Firmware
mit Mock-Frames, Abziehen und Wiederkehr. UI-Layout: alle Ansichten mit Mock-Daten im Host-Renderer
(`docs/UI.md`).

Nicht abgedeckt (nur auf Hardware prüfbar): `uart_client.c`, `storage.c`, Eingabe-Handling in
`wifi_rssi_finder.c`, echtes Display.

## Firmware (BW16) – nur bauen

```powershell
powershell -ExecutionPolicy Bypass -File tools\build_firmware.ps1
```
- Werkzeug: `tools/arduino-cli/arduino-cli.exe` 1.6.0, Paket `realtek:AmebaD@3.1.7`
  (Index `https://github.com/Ameba-AIoT/ameba-arduino-d/raw/master/Arduino_package/package_realtek_amebad_index.json`),
  FQBN `realtek:AmebaD:Ai-Thinker_BW16`.
- Das Paket wird in einen kurzen Arbeitsordner installiert (Standard `%TEMP%\wrfbuild`), weil die
  Paket-GCC 6.5 an Windows-Pfaden über 260 Zeichen scheitert. Der eigene `%LOCALAPPDATA%\Arduino15` bleibt unberührt.
- Ausgabe: `dist/firmware/` mit den drei Images, die geflasht werden (`km0_boot_all.bin`, `km4_boot_all.bin`,
  `km0_km4_image2.bin`), `application.axf` und `SHA256SUMS.txt`.
- Erwartet: `Sketch uses 684796 bytes (32%)`, SHA-256 `d407f889e081ed76a8b89375e36ec9337914a46336410fb24295d1526bf5335e`.
- Das Skript ruft **nie** `upload` auf. Flashen: `tools/flash_firmware.ps1`, siehe `docs/FLASH_AND_TEST.md`.

## Testwerkzeug und Simulator

`tools/run_tests.sh` baut unter Windows zusätzlich `build/wrf_sim.exe` (Firmware-Kern + Mock-Funk über stdin/stdout)
und lässt `tools/wrf_serial_test.py --sim` dagegen laufen. Erwartet: `22 OK, 0 WARN, 0 FAIL`.
Am echten Board: `python tools/wrf_serial_test.py --port COMx` (braucht `pyserial`).
