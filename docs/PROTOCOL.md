# UART-Protokollreferenz

Zwei Dialekte. Die FAP erkennt automatisch, welcher vorliegt.

| | **compat** (Original-5Ghost-Firmware) | **wrf/2** (eigene Firmware, `src/firmware`) |
|---|---|---|
| Quelle | belegt aus Original-FAP-Quellcode, siehe `PHASE0_AUDIT.md` §5 | festgelegt in diesem Dokument |
| Erkennung | `IDENT:` mit `proto=1` oder gar keine IDENT-Antwort | `IDENT:` mit `proto=2` und `feat=…rssi_track…` |
| AP-Zeilen | `AP:` (SSID **ohne** Escaping) | `AP2:` (SSID percent-encoded) |
| RSSI-Suche | wiederholte `LISTAP`-Sweeps (~1 Wert / 11 s) | Streaming `RSSI_START` (2 Werte / s) |

## Physik (gilt für beide)

- Flipper: USART1 am GPIO-Header (Pin 13 TX, Pin 14 RX), 115200 Baud 8N1.
  Belegt: Original `uart_helper.c` Z. 170. Board-seitige Pins: **nicht belegt** (offene Frage).
  BW16 hat zwei UARTs: `Serial` = PA7/PA8 (LOG, am USB-CH340) und `Serial1` = PB1 TX / PB2 RX
  (`variant.h` Z. 114–119). Annahme nach delfyRTL: Flipper an `Serial1`. Die eigene Firmware bedient
  deshalb beide und antwortet auf dem Port, über den der Befehl kam.
- Zeilenende `\n`; ein vorangehendes `\r` wird toleriert.
- Max. Zeilenlänge Board → Flipper: 256 Byte. Längere Zeilen verwirft die FAP vollständig.
- Max. Befehlszeile Flipper → Board: 96 Byte (AmebaD-RX-Ring nur 128 Byte, Original-CHANGELOG 2.7.4).
- Immer nur **ein** laufender Befehl: Die FAP sendet keinen neuen Scan, solange ein Sweep läuft.

## Befehle (Flipper → Board)

| Befehl | compat | wrf/2 | Antwort |
|---|---|---|---|
| `HELLO` | ✓ belegt | ✓ | `IDENT:k=v;k=v…` |
| `LISTAP` | ✓ belegt | ✓ | n × `AP:`/`AP2:`, dann `SCAN:OK` oder `SCAN:ERR…` |
| `LISTAP 3` | ✓ belegt (FW ≥ 2.8.0) | ✓ (1–3) | wie oben, Ergebnisse über 3 Runden |
| `STOP` | ✓ belegt | ✓ | keine; beendet Scan/Tracking |
| `RSSI_START <BSSID> <Kanal>` | – (`ERR:UNKNOWN`) | ✓ | `RSSI:`-Zeilen alle 500 ms |
| `RSSI_STOP` | – | ✓ | `RSSI:END` |
| `PING` | – | ✓ | `PONG` (hält zugleich einen RSSI-Stream am Leben) |
| `CAPS` | – | ✓ | `CAPS:listap,rssi_track` |

Die FAP sendet **ausschließlich** diese Befehle. `REGION`, `RGB*` und alle aktiven/störenden Befehle
der Original-Firmware werden nie gesendet.

## Antworten (Board → Flipper)

### `IDENT:`
```
IDENT:brand=5GHOST;fw=2.9.0;proto=1;caps=DSEBHLICKP;board=A1;auth=U;uid=A1B2C3D4   (Original, Beispiel aus Kommentar ghost5.c Z. 9518)
IDENT:brand=WRF;fw=0.1.0;proto=2;feat=listap,rssi_track                              (eigene Firmware)
```
Unbekannte Schlüssel werden ignoriert, Werte auf Puffergröße gekürzt. Die FAP nutzt `brand`, `fw`,
`proto`, `caps` (nur Anzeige) und `feat`. Kein Feature-Gating anhand von `auth`/`uid`.

### `AP:` (compat)
```
AP:<idx>|<ssid>|<bssid>|<kanal>|<security>|<rssi>|<pmf>
AP:<idx>|<ssid>|<bssid>|<kanal>|<security>|<rssi>          (ältere Firmware, pmf fehlt)
```
- `ssid`: leer = verstecktes Netz. Nicht maskiert. Die FAP liest `idx` von links und die festen Felder
  von rechts, damit ein `|` in der SSID nicht die anderen Felder verschiebt.
  Nicht-ASCII-Bytes werden als `?` angezeigt.
- `bssid`: `AA:BB:CC:DD:EE:FF` (auch ohne Doppelpunkte akzeptiert).
- `kanal`: 1–196; > 14 = 5 GHz.
- `security`: Realtek-Bitmaske (WEP 0x1, TKIP 0x2, AES 0x4, SHARED 0x8000, WPA 0x200000,
  WPA2 0x400000, WPA3 0x800000).
- `rssi`: dBm. Werte außerhalb −120…−1 gelten als **ungültig** (nie als 0 dBm).
- `pmf`: 0 aus, 1 optional, 2 erforderlich; leer/fehlend = unbekannt.

### `AP2:` (wrf/2)
Gleiches Feldlayout. SSID-Bytes außerhalb 0x20–0x7E sowie `|` und `%` werden als `%XX` kodiert
(max. 96 Zeichen). Ungültige `%`-Sequenzen machen die Zeile ungültig.

### `RSSI:` (wrf/2)
```
RSSI:<bssid>|<kanal>|<rssi>|<board_ms>
RSSI:<bssid>|<kanal>|-|<board_ms>          (kein Frame in dieser Periode)
RSSI:END                                    (Stream beendet: RSSI_STOP, STOP oder 60 s ohne Befehl)
```

### Fehler
```
SCAN:ERR[ <grund>]        Scan fehlgeschlagen / Timeout
ERR:UNKNOWN               Befehl unbekannt (normal bei compat für RSSI_START)
ERR:<VERB>:<code>         z. B. ERR:LISTAP:busy, ERR:RSSI_START:radio, ERR:CMD:args
```

## Zeitlimits

| Was | Wert | Wo |
|---|---|---|
| IDENT-Wartezeit | 2,4 s, `HELLO` alle 400 ms | FAP `session.c` |
| LISTAP-Sweep | 25 s (× 3 bei `LISTAP 3`) | FAP; Original nutzt denselben Wert |
| aufeinanderfolgende Sweep-Timeouts beim Suchen → Fehler | 3 | FAP |
| RSSI-Stream ohne Wert → „nicht gesehen“ | 3 s | FAP |
| Keep-alive `PING` im Stream | 10 s | FAP |
| Scan-Abbruch in eigener Firmware | 30 s | Firmware `config.h` |
| RSSI-Stream endet ohne Befehl | 60 s | Firmware `config.h` |

## Versionierung

- `proto` in `IDENT` ist die Protokollversion. Die FAP aktiviert wrf/2-Funktionen nur bei `proto>=2`
  **und** passendem `feat`-Wort. Neue Fähigkeiten kommen als neue `feat`-Wörter hinzu; unbekannte
  Wörter werden ignoriert (vorwärtskompatibel).
- Unbekannte Zeilenpräfixe werden gezählt und ignoriert, nicht als Fehler behandelt.
