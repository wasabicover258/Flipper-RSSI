# Phase 0 – Bestandsaufnahme 5Ghost WiFi Lab

Stand: 15.12.2026 · Geprüfter Checkout: `legacy/5g` = `https://github.com/pingequalab/5ghost-wifi-lab`,
Commit `b3f68d5` („release: v2.9.0 lockstep + RGB Pro“), Tag `v2.9.0`. Keine Submodule.

Der Altbestand liegt unverändert unter `legacy/5g/` und wird nur gelesen. Alle Zeilenangaben
beziehen sich auf diesen Commit.

## 1. Dateiliste (Altbestand)

| Pfad | Inhalt |
|---|---|
| `5ghost_wifi_lab.fap` | vorkompilierte FAP 2.9.0 (185 180 B) |
| `fap/` | **Quellcode der FAP** (C, ~14 650 Zeilen; `ghost5.c` allein 9 862) |
| `fap/application.fam` | Manifest: `appid="5ghost_wifi_lab"`, `entry_point="ghost5_app"`, `fap_libs=["assets","hwdrivers"]` |
| `fap/uart_helper.c/.h`, `ring_buffer.c/.h` | UART-Zeilenleser (Herkunft jamisonderek, MIT) |
| `fap/ident_parse.c/.h` | Parser für die `IDENT:`-Antwort (PINGEQUA, „clean-room“) |
| `fap/files/oui.txt` | OUI-Starterliste (Quelle: Wireshark `manuf`) |
| `fap/files/portals/*.html` | Captive-Portal-Seiten (Evil-Portal-Funktion) |
| `fap/images/`, `assets/`, `fap/screenshots/` | Grafiken, Screenshots |
| `tools/test_oui_lookup.c` | einziger Host-Test im Repo |
| `README.md`, `CHANGELOG.md`, `fap/changelog.md` | Dokumentation |
| `LICENSE`, `NOTICE.md`, `fap/NOTICE.md` | Lizenz / Attribution |

**Nicht vorhanden:** Board-Firmware-Quellcode, Firmware-Binärdatei, Build-Skripte für die
Firmware, `tools/bw16.py` (im CHANGELOG erwähnt, aber nicht im Repo).
GitHub-Releases (v2.8.0 – v2.9.0) enthalten nur `.fap`-Dateien und `SHA256SUMS.txt`.

## 2. Lizenzlage

| Komponente | Lizenz | Nachweis |
|---|---|---|
| FAP-Quellcode | MIT, © 2026 PINGEQUA, © 2025 gorebrau | `LICENSE` Z. 1–8 |
| `uart_helper.*`, `ring_buffer.*` | MIT (jamisonderek / CodeAllNight) | `NOTICE.md`, `@author CodeAllNight` |
| Board-Firmware | **geschlossen/proprietär** | `README.md` Z. 121: „app MIT · fw closed“ |
| delfyRTL-Firmware (Vorgänger, nicht Teil des Repos) | GPLv3 | `NOTICE.md` |
| `oui.txt` | aus Wireshark `manuf` abgeleitet – Lizenz der Daten **ungeklärt** (Wireshark: GPLv2; Rohdaten IEEE) | Kopf von `fap/files/oui.txt` |

Folgerungen:
- MIT-Code darf mit Copyright-Hinweis übernommen werden. Die neue FAP übernimmt **keinen** Code
  wörtlich, sondern implementiert den Parser neu; das Protokollformat (Fakten) wird belegt zitiert.
- Die Original-Firmware wird nicht dekompiliert. Eigene Firmware ist nur aus öffentlichen
  SDK-Quellen möglich (siehe Abschnitt 4).
- `oui.txt` wird **nicht** übernommen, bis Herkunft und Lizenz geklärt sind.

## 3. FAP-Build-Schritte (Original)

- Werkzeug: `ufbt` (README nennt zwei Builds, `.gitignore` enthält `.ufbt/`, `dist/`).
- Zwei Ziel-APIs: **88.2** (Official 1.5.1, Unleashed, RogueMaster) und **87.1** (Momentum mntm-012,
  Official 1.4.3) – `README.md` Z. 224–229.
- Hinweis aus README Z. 83: `strtok` und `strcat` sind in Official-Firmware gesperrt.
- Expansion-Dienst muss **vor** dem Belegen der USART deaktiviert werden (`ghost5.c` Z. 9835–9837,
  CHANGELOG Z. 95).

## 4. Firmware-/SDK-Verfügbarkeit

- Originalfirmware: nur über den Browser-Flasher `flash.pingequa.com/devices/bw16-5ghost`;
  Quellen nicht verfügbar → **Feature-Parität nicht erreichbar.**
- CHANGELOG Z. 386–388 nennt als Grundlage „Ameba 3.1.7“ (Realtek-Ameba-Arduino-Paket für AmebaD) und
  Z. 425–426 den 128-B-UART-RX-Ring (`SERIAL_BUFFER_SIZE`, `RingBuffer.h`). Daraus folgt (Annahme, noch
  nicht verifiziert): Eine eigene Firmware ist mit dem öffentlichen Ameba-Arduino-Paket baubar.
- Offen: Lizenz der vorkompilierten Realtek-Bibliotheken im Arduino-Paket, Board-Pinbelegung (BW16
  UART zum Flipper), Bootloader-/Download-Modus des 5Ghost-Boards.
- ~~Status: Firmware-Build BLOCKIERT~~ → Nachtrag 15.12.2026: (a) Toolchain installiert, Funk-API und
  Lizenzen geprüft, eigene Firmware kompiliert (`docs/FIRMWARE.md`); (b) Download-Modus belegt
  (Flasher-Seite), Flipper-UART-Pin weiter Annahme; (c) Recovery **weiterhin ungetestet → Flashen gesperrt.**

## 5. Bestätigte UART-Fakten

Physik: Flipper `FuriHalSerialIdUsart` (USART1, GPIO-Pins 13 TX / 14 RX), **115200 Baud**
(`uart_helper.c` Z. 170), Zeilenende `\n`, Sende-Helfer hängt `\n` an (`uart_helper.c` Z. 254–256).
Firmware-seitiger RX-Ring nur **128 B** → Befehlszeilen deutlich kürzer halten (CHANGELOG Z. 425–430).

| Befehl (FAP → Board) | Antwort(en) | Nachweis | Für neue FAP |
|---|---|---|---|
| `HELLO` | `IDENT:brand=5GHOST;fw=2.8.0;proto=1;caps=…;board=…;auth=…;uid=…` | `ghost5.c` Z. 2472, 9516–9519; `ident_parse.h` | ja |
| `LISTAP` | n × `AP:idx\|ssid\|bssid\|ch\|security\|rssi\|pmf`, optional `APX:idx\|ht=..\|off=..\|cc=..\|pc=..`, Abschluss `SCAN:OK` | `ghost5.c` Z. 2578, 9149–9251; CHANGELOG Z. 401 | ja |
| `LISTAP 3` | wie oben, 3 Runden zusammengeführt | `ghost5.c` Z. 2576 | ja (optional) |
| `STOP` | – | `ghost5.c` Z. 2431, 9855 | ja (beim Beenden) |
| `REGION US/EU/JP/LAB` | – | `ghost5.c` Z. 993–999 | **nein** (keine stillschweigende Regionsänderung) |
| `BLESCAN` | `BLE:idx\|type\|addr\|rssi\|mfg\|name`, `BLERAW:…`, `BLE:OK` | `ghost5.c` Z. 6559, 9252–9317 | später (Phase 5+) |
| beliebiger unbekannter Befehl | `ERR:UNKNOWN` | `ghost5.c` Z. 9494–9502 | Fehlerpfad |
| allgemeiner Fehler | `ERR:<VERB>:<code>`, `ERR:AUTH` | `ghost5.c` Z. 9494–9515 | Fehlerpfad |

Feldsemantik `AP:` (belegt):
- `ssid` darf leer sein (verstecktes Netz); Felder werden manuell getrennt, nicht mit `strtok`
  (`ghost5.c` Z. 9154–9157). **Kein Escaping**: ein `|` in der SSID verschiebt Felder – nicht
  dokumentiert, wie die Firmware das behandelt (offene Frage).
- `ch` > 14 ⇒ 5 GHz (`ghost5.c` Z. 815–816). Gescannt: 2,4 GHz 1–13, 5 GHz 36–165 inkl. DFS (README Z. 174).
- `security` = Realtek-Bitmaske (`WEP 0x1, TKIP 0x2, AES 0x4, SHARED 0x8000, WPA 0x200000, WPA2 0x400000,
  WPA3 0x800000`, `ghost5.c` Z. 49–56).
- `pmf`: 0 = aus, 1 = optional/capable, ≥2 = required, fehlt bei Alt-Firmware (`ghost5.c` Z. 741–743, 9190–9192).
- Dauer: 38 Kanäle × 280 ms ≈ **10,6 s** pro Sweep; Original-Timeout 50 × 500 ms = 25 s (`ghost5.c` Z. 351, 2896–2904).

**Nicht vorhanden:** ein Befehl für kontinuierliche RSSI-Messung einer einzelnen BSSID. Der RSSI Finder
kann im Kompatibilitätsmodus nur wiederholte `LISTAP`-Sweeps auswerten (≈ 1 Messwert / 11 s).

## 6. Funktionsmatrix

| Vorhandene Funktion | Quellnachweis | Firmwarebedarf | Risiko | Status / nächste Aktion |
|---|---|---|---|---|
| Passiver AP-Scan 2,4/5 GHz | `LISTAP`, `ghost5.c` Z. 2578, 9149 | Original-FW ≥ 2.7.x | gering | **neu implementiert** (Kompatibilitätsmodus) |
| PMF-/Sicherheitsanzeige | `ghost5.c` Z. 49–56, 741 | wie oben | gering | **neu implementiert** |
| Mehrfach-Scan-Zusammenführung | `LISTAP 3`, `ap_merge.c` | FW ≥ 2.8.0 | gering | **neu implementiert** (eigene Zusammenführung über BSSID in der FAP) |
| Channel Map | aus `AP:`-Zeilen berechnet, CHANGELOG Z. 361–365 | keiner extra | gering | **neu implementiert** (FAP-seitig) |
| Firmware-Info (Version, Caps) | `HELLO`/`IDENT:` | alle | gering | **neu implementiert** (Anzeige, kein Auth-Gating) |
| RSSI Finder | – (neu) | `LISTAP` reicht; schneller nur mit eigener FW | mittel (langsame Rate) | **neu implementiert**, Schnellmodus BLOCKIERT (fehlt: FW-Befehl für Einzelkanal-RSSI) |
| BLE-Scan | `BLESCAN`, `ghost5.c` Z. 6559, 9256 | Original-FW | gering | **später** (Phase 5, Format belegt) |
| OUI-Herstellernamen | `oui_lookup.c`, `files/oui.txt` | keiner | Lizenz ungeklärt | **nicht verfügbar** bis Datenherkunft geklärt; Leser für eigene, vom Nutzer gelieferte Datei möglich |
| Regionseinstellung | `REGION …` | Original-FW | Funkrecht | **bewusst ausgeschlossen** (keine stillschweigende Änderung) |
| RGB-LED-Steuerung | `RGB*`, `rgb_config.c` | FW ≥ 2.8.0 | gering, kein Nutzen | **nicht übernommen** |
| GATT-Recon (aktiv verbinden) | `BLEGATTPROBE` | Original-FW | aktiver Zugriff auf fremde Geräte | **bewusst ausgeschlossen** |
| Deauth, Beacon-Spam, Evil Portal, Create AP | `DEAUTH*`, `BEACONSPAM`, `PORTAL`, `APSTART` | – | Störung / Credential-Capture | **bewusst ausgeschlossen** (Sicherheitsgrenze des Briefings) |
| Handshake-/PMKID-Capture, Guided Audit | `CAPTURE`, `PMKID`, `guided_audit.c` | – | Passwortangriff | **bewusst ausgeschlossen** |
| BLE-Advert-Replay, iBeacon-Spoof, BadBLE HID | `BLEADV`, `BLEIBEACON`, `BADBLE*` | – | Spoofing / Injektion | **bewusst ausgeschlossen** |

## 7. Offene Fragen

1. Wie maskiert die Original-Firmware `|`, Steuerzeichen und Nicht-ASCII-Bytes in SSIDs?
   (Test: AP mit SSID `a|b` und UTF-8-SSID anlegen und Rohzeile loggen.)
2. Maximale Länge einer `AP:`-Zeile? Die FAP kürzt auf 160 B (`ghost5.c` Z. 9158).
3. Antwortet die Firmware auf `STOP` während eines laufenden `LISTAP`? Der Original-FAP wartet stets bis `SCAN:OK`/Timeout.
4. Board-Revision und welche BW16-UART (PA7/PA8 oder PB1/PB2) am Flipper-Header liegt. Download-Modus inzwischen belegt (`docs/FIRMWARE.md`).
5. Gibt es `SCAN:ERR` auch als Antwort auf `LISTAP` (CHANGELOG Z. 431 nennt es für `SCAN`)? Die neue FAP behandelt es vorsorglich als Fehler.

## 8. Recovery-Plan

1. **Vor allem anderen:** Version der vorhandenen Board-Firmware notieren (Original-App → About, oder
   `IDENT:`-Zeile in der Debugansicht der neuen FAP).
2. Original-FAP (`5ghost_wifi_lab-official-api88.2.fap` bzw. `…-api87.1.fap`) + `SHA256SUMS.txt` des
   Release v2.9.0 lokal sichern. Die neue FAP hat eine eigene `appid` und ersetzt nichts.
3. Firmware-Recovery = Browser-Flasher `https://flash.pingequa.com/devices/bw16-5ghost` (laut README Z. 84).
   Dieser Weg muss **einmal mit der Original-Firmware erfolgreich durchgespielt** werden, bevor eine
   eigene Firmware geflasht wird.
4. Bis dahin: kein Flashen. Die neue FAP spricht nur die vorhandene Firmware an (nur lesende Befehle
   `HELLO`, `LISTAP`, `STOP`).
